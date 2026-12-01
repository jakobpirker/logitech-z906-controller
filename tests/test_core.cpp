// Tests of the non-blocking core against a simulated amplifier and a fake clock.

#include <algorithm>
#include <cstdio>
#include <initializer_list>
#include <vector>

#include "../lib/logitech_z906/src/logitech_z906_core.hpp"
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

static Config esphome_config() {
  Config c;
  c.command_attempts = 2;
  c.boot_delay_ms = 800;
  c.refresh_after_power_on = true;
  c.power_on_input = static_cast<int16_t>(StatusActiveInput::INPUT_3);
  c.power_on_effect = static_cast<int16_t>(StatusEffectType::EFFECT_4_1);
  return c;
}

struct Rig {
  FakePort port;
  Controller ctl;
  explicit Rig(const Config &cfg = Config{}, uint32_t start_clock = 0) : ctl(port, cfg) {
    port.clock.now = start_clock;
    ctl.begin();
  }
  // runs the core, one clock tick per iteration
  void run(uint32_t max_ms = 30000) {
    for (uint32_t i = 0; i < max_ms && ctl.busy(); i++) {
      ctl.loop();
      port.clock.now++;
    }
  }
  void advance(uint32_t ms) {
    for (uint32_t i = 0; i < ms; i++) {
      ctl.loop();
      port.clock.now++;
    }
  }
  OpState state(OpId id) const { return ctl.op_state(id); }
  const Bytes &tx() const { return port.amp.tx_log; }
  int count(uint8_t b) const {
    int n = 0;
    for (uint8_t x : tx())
      if (x == b)
        n++;
    return n;
  }
  bool power_on() {
    OpId id = ctl.set_power(true);
    run();
    return state(id) == OpState::Ok;
  }
};

// ---------------------------------------------------------------------------

static void test_begin() {
  Rig r;
  CHECK((r.port.pin_events == std::vector<bool>{false}));
  CHECK(!r.ctl.busy());
  CHECK(!r.ctl.powered());
  CHECK(!r.ctl.is_on());
  CHECK(r.tx().empty());
}

static void test_power_on_default_config() {
  Rig r;
  OpId id = r.ctl.set_power(true);
  CHECK(id != 0);
  CHECK(r.state(id) == OpState::Pending);
  r.run();
  CHECK(r.state(id) == OpState::Ok);
  CHECK((r.tx() == Bytes{0x34, 0x11, 0x39}));  // probe, power on, mute off - nothing else
  CHECK((r.port.pin_events == std::vector<bool>{false, true}));
  CHECK(r.ctl.powered());
  CHECK(r.ctl.power_target());
  CHECK(r.ctl.has_status());
  CHECK(r.port.amp.standby == 0);
  CHECK(!r.port.amp.tripped);
}

static void test_power_on_esphome_config() {
  Rig r(esphome_config());
  OpId id = r.ctl.set_power(true);
  uint32_t t0 = r.port.clock.now;
  // nothing may be sent during the boot delay
  r.advance(790);
  CHECK(r.tx().empty());
  CHECK((r.port.pin_events == std::vector<bool>{false, true}));
  r.run();
  CHECK(r.state(id) == OpState::Ok);
  CHECK((r.tx() == Bytes{0x34, 0x11, 0x39, 0x03, 0x15, 0x34}));  // probe, on, mute off, input 3, effect 4.1, refresh
  CHECK(r.port.clock.now - t0 >= 800);
  CHECK(r.ctl.is_on());
  CHECK(r.port.amp.active_input == 2);
  CHECK(r.port.amp.effects[2] == 2);
  CHECK(r.ctl.active_input() == 2);
  CHECK(r.ctl.active_effect() == StatusEffectType::EFFECT_4_1);
  CHECK(!r.port.amp.tripped);
}

static void test_set_power_is_idempotent() {
  Rig r(esphome_config());
  CHECK(r.ctl.set_power(true) != 0);
  CHECK(r.ctl.set_power(true) == 0);  // already pending
  r.run();
  CHECK(r.ctl.set_power(true) == 0);  // already on
  CHECK(r.ctl.set_power(true, true) != 0);  // forced
  r.run();
  CHECK(r.ctl.set_power(false) != 0);
  r.run();
  CHECK(r.ctl.set_power(false) == 0);  // already off
}

static void test_power_off() {
  Rig r;
  r.power_on();
  size_t before = r.tx().size();
  OpId id = r.ctl.set_power(false);
  r.run();
  CHECK(r.state(id) == OpState::Ok);
  CHECK((Bytes(r.tx().begin() + before, r.tx().end()) == Bytes{0x36, 0x10}));
  CHECK((r.port.pin_events == std::vector<bool>{false, true, false}));
  CHECK(!r.ctl.powered());
  CHECK(!r.ctl.power_target());
  CHECK(!r.ctl.has_status());
}

static void test_power_off_always_succeeds() {
  Rig r;
  r.port.amp.silent = true;
  OpId id = r.ctl.set_power(false, true);  // forced, the amp is off and does not echo
  r.run();
  CHECK(r.state(id) == OpState::Ok);
  CHECK((r.tx() == Bytes{0x36, 0x10}));
}

static void test_power_on_probe_never_exceeds_two_requests() {
  for (int attempts = 1; attempts <= 3; attempts++) {
    Config cfg;
    cfg.command_attempts = static_cast<uint8_t>(attempts);
    Rig r(cfg);
    r.port.amp.silent = true;
    OpId id = r.ctl.set_power(true);
    r.run();
    CHECK(r.state(id) == OpState::Failed);
    CHECK((r.tx() == Bytes{0x34, 0x34}));
    CHECK((r.port.pin_events == std::vector<bool>{false, true, false}));
    CHECK(!r.ctl.powered());
    CHECK(!r.ctl.power_target());
    CHECK(!r.port.amp.tripped);
  }
}

static void test_power_on_first_answer_corrupt() {
  Rig r;
  r.port.amp.corrupt_checksums = 1;
  CHECK(r.power_on());  // second probe succeeds
  CHECK(r.count(0x34) == 2);
  CHECK(!r.port.amp.tripped);
}

static void test_power_on_slow_answer() {
  Rig r;
  r.port.amp.latency_ms = 1500;  // answer to the first probe arrives after its timeout
  CHECK(r.power_on());
  CHECK(r.count(0x34) == 2);
  CHECK(!r.port.amp.tripped);
}

static void test_abort_marks_queued_operations_failed() {
  Rig r;
  r.port.amp.silent = true;
  OpId power = r.ctl.set_power(true);
  OpId temp = r.ctl.request(Request::TEMPERATURE);
  OpId cmd = r.ctl.send_command(Command::SET_INPUT_1);
  r.run();
  CHECK(r.state(power) == OpState::Failed);
  CHECK(r.state(temp) == OpState::Failed);
  CHECK(r.state(cmd) == OpState::Failed);
  CHECK(!r.ctl.busy());
  CHECK((r.tx() == Bytes{0x34, 0x34}));  // queued requests never reached the amplifier
}

static void test_slow_boot_with_boot_delay() {
  // amplifier needs 1500 ms after the pin went high; with a 2000 ms boot delay the first probe works
  Config cfg;
  cfg.boot_delay_ms = 2000;
  Rig r(cfg);
  r.port.amp.boot_ms = 1500;
  CHECK(r.power_on());
  CHECK(r.count(0x34) == 1);
}

static void test_volume_coalescing() {
  Rig r;
  r.power_on();
  r.port.amp.volume_rear = 9;  // changed with the remote since the last status
  OpId first = r.ctl.set_volume(10);
  OpId last = first;
  for (uint8_t v = 11; v <= 19; v++) {
    last = r.ctl.set_volume(v);
    CHECK(last == first);  // coalesced into the queued write
  }
  r.run();
  CHECK(r.state(first) == OpState::Ok);
  CHECK(r.port.amp.frames_in.size() == 1);  // exactly one write
  CHECK(r.port.amp.volume_all == 19);       // with the latest value
  CHECK(r.port.amp.frames_in.back()[4] == 9);  // the refreshed status was written back, not a stale copy
  CHECK(r.count(0x34) == 2);  // power-on probe + one refresh before the write
  CHECK(r.ctl.volume_raw() == 19);
}

static void test_volume_during_write_makes_new_write() {
  Rig r;
  r.port.amp.latency_ms = 20;
  r.power_on();
  OpId a = r.ctl.set_volume(10);
  // run until the first frame is on the wire
  for (int i = 0; i < 2000 && r.port.amp.frames_in.empty(); i++) {
    r.ctl.loop();
    r.port.clock.now++;
  }
  CHECK(r.port.amp.frames_in.size() == 1);
  OpId b = r.ctl.set_volume(11);
  CHECK(b != a);
  r.run();
  CHECK(r.port.amp.frames_in.size() == 2);
  CHECK(r.port.amp.volume_all == 11);
  CHECK(r.state(a) == OpState::Ok);
  CHECK(r.state(b) == OpState::Ok);
}

static void test_volume_clamped() {
  Rig r;
  r.power_on();
  r.ctl.set_volume(200);
  r.run();
  CHECK(r.port.amp.volume_all == 43);
}

static void test_stale_status_is_not_written_back() {
  Rig r;
  r.power_on();
  r.port.amp.silent = true;
  r.port.clock.now += 6000;  // cached status is older than 5 s
  OpId id = r.ctl.set_volume(5);
  r.run();
  CHECK(r.state(id) == OpState::Failed);
  CHECK(r.port.amp.frames_in.empty());  // no frame was sent
  CHECK(r.port.amp.volume_all == 20);
}

static void test_recent_status_is_written_even_if_refresh_fails() {
  Rig r;
  r.power_on();
  r.port.amp.silent = true;
  r.port.clock.now += 2000;
  OpId id = r.ctl.set_volume(5);
  r.run();
  CHECK(r.port.amp.frames_in.size() == 1);  // refresh failed, but the cache is young enough
  CHECK(r.state(id) == OpState::Failed);    // nobody acknowledged the write
}

static void test_control_is_ignored_while_off() {
  Rig r;
  CHECK(r.ctl.set_volume(10) == 0);
  CHECK(r.ctl.set_muted(true) == 0);
  CHECK(r.ctl.volume_step(true) == 0);
  CHECK(r.ctl.select_input(StatusActiveInput::INPUT_1) == 0);
  CHECK(r.ctl.select_effect(StatusEffectType::EFFECT_3D) == 0);
  CHECK(r.ctl.poll() == 0);
  r.run();
  CHECK(r.tx().empty());
}

static void test_commands_and_refresh() {
  Rig r(esphome_config());
  r.power_on();
  size_t before = r.tx().size();

  OpId id = r.ctl.select_input(StatusActiveInput::INPUT_2);
  r.run();
  CHECK(r.state(id) == OpState::Ok);
  CHECK((Bytes(r.tx().begin() + before, r.tx().end()) == Bytes{0x05, 0x34}));  // input 2 is command 0x05
  CHECK(r.ctl.active_input() == 1);

  before = r.tx().size();
  r.ctl.select_effect(StatusEffectType::EFFECT_3D);
  r.run();
  CHECK((Bytes(r.tx().begin() + before, r.tx().end()) == Bytes{0x14, 0x34}));
  CHECK(r.ctl.active_effect() == StatusEffectType::EFFECT_3D);

  r.ctl.set_muted(true);
  r.run();
  CHECK(r.ctl.muted());
  CHECK(r.port.amp.mute == 1);
  r.ctl.set_muted(false);
  r.run();
  CHECK(!r.ctl.muted());

  uint8_t volume = r.port.amp.volume_all;
  r.ctl.volume_step(true);
  r.run();
  CHECK(r.port.amp.volume_all == volume + 1);
  CHECK(r.ctl.volume_raw() == volume + 1);
  r.ctl.volume_step(false);
  r.run();
  CHECK(r.port.amp.volume_all == volume);
}

static void test_command_failure_drops_refresh() {
  Rig r(esphome_config());
  r.power_on();
  r.port.amp.silent = true;
  size_t before = r.tx().size();
  OpId id = r.ctl.select_input(StatusActiveInput::INPUT_5);
  r.run();
  CHECK(r.state(id) == OpState::Failed);
  CHECK((Bytes(r.tx().begin() + before, r.tx().end()) == Bytes{0x06, 0x06}));  // 2 attempts, then no refresh
}

static void test_relative_volume_commands_are_not_repeated() {
  Config cfg;
  cfg.command_attempts = 3;
  Rig r(cfg);
  r.port.amp.silent = true;
  OpId up = r.ctl.send_command(Command::VOLUME_ALL_UP);
  OpId input = r.ctl.send_command(Command::SET_INPUT_1);
  r.run();
  CHECK(r.state(up) == OpState::Failed);
  CHECK(r.state(input) == OpState::Failed);
  CHECK(r.count(0x08) == 1);  // a lost echo must not step the volume twice
  CHECK(r.count(0x02) == 3);
}

static void test_command_timeout_and_attempts() {
  for (int attempts = 1; attempts <= 3; attempts++) {
    Config cfg;
    cfg.command_attempts = static_cast<uint8_t>(attempts);
    Rig r(cfg);
    r.port.amp.silent = true;
    uint32_t t0 = r.port.clock.now;
    OpId id = r.ctl.send_command(Command::SET_INPUT_4);
    r.run();
    CHECK(r.state(id) == OpState::Failed);
    CHECK(r.count(0x04) == attempts);
    uint32_t elapsed = r.port.clock.now - t0;
    CHECK(elapsed >= 1000u * attempts && elapsed <= 1000u * attempts + 5);
  }
}

static void test_command_echo_among_junk() {
  Rig r;
  r.port.amp.pin = true;  // responsive without a power sequence
  r.port.amp.junk_before = {0x01, 0xAA, 0x07};
  OpId id = r.ctl.send_command(Command::SET_INPUT_3);
  r.run();
  CHECK(r.state(id) == OpState::Ok);
  CHECK(r.port.amp.active_input == 2);
}

static void test_stale_bytes_are_dropped_before_sending() {
  Rig r;
  r.port.amp.pin = true;
  r.port.amp.latency_ms = 1200;
  // the echo of the first command arrives after its timeout ...
  OpId first = r.ctl.send_command(Command::SET_INPUT_1);
  r.run();
  CHECK(r.state(first) == OpState::Failed);
  r.advance(300);
  CHECK(r.port.amp.available() == 1);  // the late echo sits in the receive buffer
  // ... and must not be taken as the answer to the same command sent later
  r.port.amp.latency_ms = 200;
  uint32_t t0 = r.port.clock.now;
  OpId second = r.ctl.send_command(Command::SET_INPUT_1);
  r.run();
  CHECK(r.state(second) == OpState::Ok);
  CHECK(r.port.clock.now - t0 >= 150);  // waited for its own echo
}

static void test_wrong_echo_is_ignored() {
  Rig r;
  r.port.amp.pin = true;
  // the amplifier answers a different byte than the one sent: the junk 0x39 must not count as the echo of 0x38
  r.port.amp.junk_before = {0x39};
  OpId id = r.ctl.send_command(Command::SET_MUTE_ON);
  r.run();
  CHECK(r.state(id) == OpState::Ok);
  CHECK(r.ctl.muted());
}

static void test_status_request_and_junk() {
  Rig r;
  r.port.amp.pin = true;
  r.port.amp.junk_before = {0x00, 0xAA, 0x01, 0xAA};  // a stray start byte, junk, another start byte
  OpId id = r.ctl.request(Request::STATUS);
  r.run();
  CHECK(r.state(id) == OpState::Ok);
  CHECK(r.ctl.status().volume_all == 20);
}

static void test_status_byte_by_byte() {
  Rig r;
  r.port.amp.pin = true;
  r.port.one_byte_per_ms = true;
  OpId id = r.ctl.request(Request::STATUS);
  r.run();
  CHECK(r.state(id) == OpState::Ok);
  CHECK(r.ctl.status().active_input == 2);
}

static void test_bad_checksum_retry() {
  {
    Rig r;  // 1 attempt: a request is never repeated
    r.port.amp.pin = true;
    r.port.amp.corrupt_checksums = 1;
    OpId id = r.ctl.request(Request::STATUS);
    r.run();
    CHECK(r.state(id) == OpState::Failed);
    CHECK(r.count(0x34) == 1);
  }
  {
    Config cfg;
    cfg.command_attempts = 2;
    Rig r(cfg);  // a status write is repeated
    r.port.amp.pin = true;
    r.ctl.request(Request::STATUS);
    r.run();
    r.port.amp.corrupt_checksums = 1;
    StatusResponse frame = r.ctl.status();
    frame.volume_all = 9;
    OpId id = r.ctl.write_status(frame);
    r.run();
    CHECK(r.state(id) == OpState::Ok);
    CHECK(r.port.amp.frames_in.size() == 2);
    CHECK(r.port.amp.volume_all == 9);
  }
}

static void test_poll_failures_and_recovery() {
  Rig r;
  r.power_on();
  r.port.amp.standby = 0;
  r.ctl.request(Request::STATUS);
  r.run();
  CHECK(r.ctl.is_on());

  r.port.amp.silent = true;
  for (int i = 0; i < 3; i++) {
    CHECK(r.ctl.poll() != 0);
    r.run();
  }
  CHECK(!r.ctl.is_on());  // 3 failed polls in a row
  r.port.amp.silent = false;
  CHECK(r.ctl.poll() != 0);
  r.run();
  CHECK(r.ctl.is_on());
}

static void test_poll_only_when_idle() {
  Rig r;
  r.power_on();
  OpId a = r.ctl.poll();
  CHECK(a != 0);
  CHECK(r.ctl.poll() == 0);  // busy
  r.run();
  CHECK(r.state(a) == OpState::Ok);
}

static void test_queue_overflow_is_atomic() {
  Rig r;
  r.port.amp.pin = true;
  int accepted = 0;
  for (int i = 0; i < 40; i++)
    if (r.ctl.send_command(Command::SET_INPUT_1) != 0)
      accepted++;
  CHECK(accepted == static_cast<int>(Controller::QUEUE_CAPACITY));

  // a power-on sequence needs several steps: it is rejected as a whole, not partially queued
  Rig q;
  for (int i = 0; i < 30; i++)
    q.ctl.send_command(Command::SET_INPUT_1);
  CHECK(q.ctl.set_power(true) == 0);
  CHECK(!q.ctl.power_target());
  q.port.amp.pin = true;
  q.run();
  CHECK((q.port.pin_events == std::vector<bool>{false}));  // the pin was never raised
}

static void test_clock_rollover() {
  // boot delay and timeouts spanning the 32 bit wrap of the millisecond clock
  Rig r(esphome_config(), 0xFFFFFF00u);
  CHECK(r.power_on());
  CHECK(r.ctl.is_on());
  CHECK(r.port.clock.now < 0x10000u);  // we crossed the wrap

  Rig s(Config{}, 0xFFFFFE00u);
  s.port.amp.silent = true;
  OpId id = s.ctl.send_command(Command::SET_INPUT_1);
  s.run();
  CHECK(s.state(id) == OpState::Failed);
  CHECK(s.count(0x02) == 1);
}

static void test_trace_hooks() {
  Rig r;
  r.port.amp.pin = true;
  r.port.trace_on = true;
  OpId id = r.ctl.request(Request::STATUS);
  r.run();
  CHECK(r.state(id) == OpState::Ok);
  CHECK(r.port.traces.size() == 2);
  CHECK(r.port.traces[0].dir == TraceDir::Tx && (r.port.traces[0].bytes == Bytes{0x34}));
  CHECK(r.port.traces[1].dir == TraceDir::Rx && r.port.traces[1].bytes.size() == 24);

  // also for a transaction that times out
  r.port.traces.clear();
  r.port.amp.silent = true;
  r.ctl.send_command(Command::SET_INPUT_1);
  r.run();
  CHECK(r.port.traces.size() == 2);
  CHECK(r.port.traces[1].dir == TraceDir::Rx && r.port.traces[1].bytes.empty());
}

static void test_raw_requests() {
  Rig r;
  r.port.amp.pin = true;
  OpId t = r.ctl.request(Request::TEMPERATURE);
  r.run();
  TemperatureResponse temp;
  CHECK(r.state(t) == OpState::Ok);
  CHECK(r.ctl.last_response(temp));
  CHECK(temp.temperature_1 == 30 && temp.temperature_2 == 31 && temp.temperature_3 == 32);

  OpId g = r.ctl.request(Request::INPUT_GAIN);
  r.run();
  InputGainResponse gain;
  CHECK(r.state(g) == OpState::Ok);
  CHECK(r.ctl.last_response(gain));
  CHECK(gain.input_gain_byte_1 == 0x01 && gain.input_gain_byte_2 == 0x02 && gain.input_gain_byte_3 == 0x03);
  CHECK(!r.ctl.last_response(temp));  // the last answer is a gain frame

  OpId i = r.ctl.request(Request::IDLE_TIME);
  r.run();
  IdleTimeResponse idle;
  CHECK(r.state(i) == OpState::Ok);
  CHECK(r.ctl.last_response(idle));
  CHECK(idle.idle_time_byte_3 == 0x02);
}

static void test_requests_with_echo_in_front_of_the_frame() {
  for (int echo = 0; echo <= 1; echo++) {
    for (int bytewise = 0; bytewise <= 1; bytewise++) {
      Rig r;
      r.port.amp.pin = true;
      r.port.amp.echo_requests = echo == 1;
      r.port.one_byte_per_ms = bytewise == 1;
      r.port.trace_on = true;

      OpId t = r.ctl.request(Request::TEMPERATURE);
      r.run();
      TemperatureResponse temp;
      CHECK(r.state(t) == OpState::Ok);
      CHECK(r.ctl.last_response(temp));
      CHECK(temp.temperature_1 == 30 && temp.temperature_2 == 31 && temp.temperature_3 == 32);
      // 10 bytes on the wire with the echo, 9 without
      CHECK(r.port.traces.back().dir == TraceDir::Rx);
      CHECK(r.port.traces.back().bytes.size() == (echo ? 10u : 9u));
      if (echo)
        CHECK(r.port.traces.back().bytes[0] == 0x25);

      OpId g = r.ctl.request(Request::INPUT_GAIN);
      r.run();
      InputGainResponse gain;
      CHECK(r.state(g) == OpState::Ok && r.ctl.last_response(gain));
      CHECK(gain.input_gain_byte_3 == 0x03);
      CHECK(r.port.traces.back().bytes.size() == (echo ? 8u : 7u));

      OpId i = r.ctl.request(Request::IDLE_TIME);
      r.run();
      IdleTimeResponse idle;
      CHECK(r.state(i) == OpState::Ok && r.ctl.last_response(idle));
      CHECK(idle.idle_time_byte_3 == 0x02);
      CHECK(r.port.traces.back().bytes.size() == (echo ? 8u : 7u));

      // the status answer has no echo
      OpId st = r.ctl.request(Request::STATUS);
      r.run();
      CHECK(r.state(st) == OpState::Ok);
      CHECK(r.port.traces.back().bytes.size() == 24u);
      CHECK(r.port.traces.back().bytes[0] == 0xAA);
    }
  }

  // a corrupt checksum after the echo still fails the request
  Rig c;
  c.port.amp.pin = true;
  c.port.amp.corrupt_checksums = 1;
  OpId bad = c.ctl.request(Request::TEMPERATURE);
  c.run();
  CHECK(c.state(bad) == OpState::Failed);
}

static void test_raw_write_status_slot() {
  Rig r;
  r.port.amp.pin = true;
  StatusResponse frame;
  frame.volume_all = 3;
  OpId a = r.ctl.write_status(frame);
  CHECK(a != 0);
  CHECK(r.ctl.write_status(frame) == 0);  // only one raw write at a time
  r.run();
  CHECK(r.state(a) == OpState::Ok);
  CHECK(r.port.amp.volume_all == 3);
  CHECK(r.ctl.write_status(frame) != 0);  // slot free again
  r.run();
}

static void test_speaker_test() {
  Rig r;
  r.port.amp.pin = true;
  OpId start = r.ctl.start_speaker_test(TestSpeaker::ALL);
  r.run();
  CHECK(r.state(start) == OpState::Ok);
  CHECK(r.tx().size() == 13);
  CHECK(r.tx()[0] == 0x22);
  CHECK(r.tx()[1] == 0xAA && r.tx()[2] == 0x07 && r.tx()[3] == 0x08 && r.tx()[4] == 0x01 && r.tx()[5] == 0xFF);
  CHECK(r.tx()[10] == 0x09 && r.tx()[11] == 0x2B);
  CHECK(FakeAmp::checksum_of(r.port.amp.frames_in.back()) == r.port.amp.frames_in.back().back());
  OpId stop = r.ctl.stop_speaker_test();
  r.run();
  CHECK(r.state(stop) == OpState::Ok);
  CHECK(r.port.amp.last_test_speaker == 0);
  CHECK(r.port.amp.speaker_test_stopped == 1);

  // without an acknowledged start command the selection frame is not sent
  r.port.amp.silent = true;
  size_t frames = r.port.amp.frames_in.size();
  OpId fail = r.ctl.start_speaker_test(TestSpeaker::ALL);
  r.run();
  CHECK(r.state(fail) == OpState::Failed);
  CHECK(r.port.amp.frames_in.size() == frames);
}

static void test_mute_tracking() {
  Rig r;
  r.power_on();
  CHECK(!r.ctl.muted());
  r.ctl.send_command(Command::SET_MUTE_ON);
  r.run();
  CHECK(r.ctl.muted());  // acknowledged command
  CHECK(r.port.amp.mute == 1);

  // regression: the status frame of the real amplifier does not show the mute state (byte stays 0),
  // refreshing the status must not turn the tracked state back off
  CHECK(!r.port.amp.status_shows_mute);
  for (int i = 0; i < 3; i++) {
    r.ctl.request(Request::STATUS);
    r.run();
  }
  CHECK(r.ctl.muted());

  // a status write (volume) carries the tracked mute state
  r.ctl.set_volume(12);
  r.run();
  CHECK(r.port.amp.frames_in.back()[8] == 1);
  CHECK(r.ctl.muted());

  r.ctl.send_command(Command::SET_MUTE_OFF);
  r.run();
  CHECK(!r.ctl.muted());
  r.ctl.send_command(Command::SET_MUTE_ON);
  r.run();
  r.ctl.set_power(false);
  r.run();
  CHECK(!r.ctl.muted());  // reset by power-off
}

static void test_mute_command_with_refresh_keeps_state() {
  // set_muted() queues the command and a status refresh; the refresh must not undo the mute
  Rig r(esphome_config());
  r.power_on();
  OpId id = r.ctl.set_muted(true);
  r.run();
  CHECK(r.state(id) == OpState::Ok);
  CHECK(r.ctl.muted());
  r.ctl.set_muted(false);
  r.run();
  CHECK(!r.ctl.muted());
}

static void test_save_settings_on_change() {
  Config cfg;
  cfg.save_settings_on_change = true;
  Rig r(cfg);
  r.power_on();
  size_t before = r.tx().size();
  r.ctl.select_effect(StatusEffectType::EFFECT_3D);
  r.run();
  CHECK((Bytes(r.tx().begin() + before, r.tx().end()) == Bytes{0x14, 0x36, 0x34}));  // effect, save, refresh
  before = r.tx().size();
  r.ctl.select_input(StatusActiveInput::INPUT_2);
  r.run();
  CHECK((Bytes(r.tx().begin() + before, r.tx().end()) == Bytes{0x05, 0x36, 0x34}));
  // volume and mute are not saved: they change all the time
  before = r.tx().size();
  r.ctl.set_muted(true);
  r.ctl.set_volume(7);
  r.run();
  CHECK(std::count(r.tx().begin() + before, r.tx().end(), 0x36) == 0);

  // a failing command is not followed by a save
  r.port.amp.silent = true;
  before = r.tx().size();
  r.ctl.select_effect(StatusEffectType::EFFECT_2_1);
  r.run();
  CHECK(std::count(r.tx().begin() + before, r.tx().end(), 0x36) == 0);

  // off by default
  Rig q;
  q.power_on();
  before = q.tx().size();
  q.ctl.select_effect(StatusEffectType::EFFECT_3D);
  q.run();
  CHECK((Bytes(q.tx().begin() + before, q.tx().end()) == Bytes{0x14, 0x34}));
}

static void test_reapply_effect_after_power_on() {
  Config cfg = esphome_config();
  cfg.power_on_input = -1;
  cfg.power_on_effect = -1;
  cfg.reapply_effect_on_power_on = true;
  cfg.refresh_after_power_on = false;  // re-applying must bring its own refresh, the probe frame is useless
  Rig r(cfg);
  r.port.amp.cold_status_in_standby = true;  // the probe answer is the empty default frame
  r.port.amp.active_input = 2;               // input 3 ...
  r.port.amp.effects[2] = 1;                 // ... with the stored effect 2.1
  OpId id = r.ctl.set_power(true);
  r.run();
  CHECK(r.state(id) == OpState::Ok);
  // probe (cold frame), power on, mute off, refresh, the stored effect of the ACTIVE input sent again
  CHECK((r.tx() == Bytes{0x34, 0x11, 0x39, 0x34, 0x16}));
  CHECK(r.port.amp.effects[2] == 1);
  CHECK(r.ctl.is_on());

  // a configured default effect wins, nothing is sent again
  Config cfg2 = esphome_config();
  cfg2.reapply_effect_on_power_on = true;
  Rig q(cfg2);
  q.port.amp.cold_status_in_standby = true;
  q.power_on();
  CHECK((q.tx() == Bytes{0x34, 0x11, 0x39, 0x03, 0x15, 0x34}));

  // off by default
  Rig o;
  o.port.amp.cold_status_in_standby = true;
  o.power_on();
  CHECK((o.tx() == Bytes{0x34, 0x11, 0x39}));

  // a failing probe never gets that far
  Rig f(cfg);
  f.port.amp.silent = true;
  f.ctl.set_power(true);
  f.run();
  CHECK((f.tx() == Bytes{0x34, 0x34}));
}

static void test_reapply_effect_after_input_change() {
  Config cfg;
  cfg.reapply_effect_on_input_change = true;
  Rig r(cfg);
  r.power_on();
  r.port.amp.effects[1] = 2;  // input 2 stored with 4.1
  r.port.amp.effects[2] = 0;  // input 3 stored with 3D
  size_t before = r.tx().size();
  OpId id = r.ctl.select_input(StatusActiveInput::INPUT_2);
  r.run();
  CHECK(r.state(id) == OpState::Ok);
  // input 2, refresh, then the stored effect (4.1) of the NEW input sent again
  CHECK((Bytes(r.tx().begin() + before, r.tx().end()) == Bytes{0x05, 0x34, 0x15}));
  CHECK(r.ctl.active_input() == 1);

  before = r.tx().size();
  r.ctl.select_input(StatusActiveInput::INPUT_3);
  r.run();
  CHECK((Bytes(r.tx().begin() + before, r.tx().end()) == Bytes{0x03, 0x34, 0x14}));  // 3D of input 3

  // together with saving: save comes right after the input command
  Config both = cfg;
  both.save_settings_on_change = true;
  Rig b(both);
  b.power_on();
  b.port.amp.effects[1] = 1;  // input 2 stored with 2.1
  before = b.tx().size();
  b.ctl.select_input(StatusActiveInput::INPUT_2);
  b.run();
  CHECK((Bytes(b.tx().begin() + before, b.tx().end()) == Bytes{0x05, 0x36, 0x34, 0x16}));

  // a failing input command is not followed by anything
  Rig f(cfg);
  f.power_on();
  f.port.amp.silent = true;
  before = f.tx().size();
  OpId fail = f.ctl.select_input(StatusActiveInput::INPUT_5);
  f.run();
  CHECK(f.state(fail) == OpState::Failed);
  CHECK((Bytes(f.tx().begin() + before, f.tx().end()) == Bytes{0x06}));

  // off by default
  Rig o;
  o.power_on();
  before = o.tx().size();
  o.ctl.select_input(StatusActiveInput::INPUT_2);
  o.run();
  CHECK((Bytes(o.tx().begin() + before, o.tx().end()) == Bytes{0x05, 0x34}));
}

static void test_channel_volumes() {
  using Ch = Controller::VolumeChannel;
  Rig r;
  r.power_on();
  CHECK(r.ctl.channel_volume(Ch::Rear) == 21);
  CHECK(r.ctl.channel_volume(Ch::Center) == 22);
  CHECK(r.ctl.channel_volume(Ch::Subwoofer) == 23);

  // only the rear level changes, everything else is written back as read
  OpId id = r.ctl.set_channel_volume(Ch::Rear, 30);
  r.run();
  CHECK(r.state(id) == OpState::Ok);
  CHECK(r.port.amp.volume_rear == 30);
  CHECK(r.port.amp.volume_all == 20 && r.port.amp.volume_center == 22 && r.port.amp.volume_sub == 23);
  CHECK(r.ctl.channel_volume(Ch::Rear) == 30);
  CHECK(r.ctl.volume_raw() == 20);

  // several channels in a row share one write; the latest value per channel wins
  size_t frames = r.port.amp.frames_in.size();
  OpId a = r.ctl.set_channel_volume(Ch::Center, 5);
  OpId b = r.ctl.set_channel_volume(Ch::Subwoofer, 6);
  OpId c = r.ctl.set_channel_volume(Ch::Center, 7);
  OpId d = r.ctl.set_volume(8);
  CHECK(a == b && b == c && c == d);
  r.run();
  CHECK(r.port.amp.frames_in.size() == frames + 1);
  CHECK(r.port.amp.volume_center == 7 && r.port.amp.volume_sub == 6 && r.port.amp.volume_all == 8);
  CHECK(r.port.amp.volume_rear == 30);  // untouched

  // clamped, and the values of an earlier write are not sent again
  r.ctl.set_channel_volume(Ch::Subwoofer, 250);
  r.run();
  CHECK(r.port.amp.volume_sub == 43);
  r.port.amp.volume_center = 11;  // changed with the remote
  r.ctl.set_channel_volume(Ch::Rear, 12);
  r.run();
  CHECK(r.port.amp.volume_center == 11 && r.port.amp.volume_rear == 12);

  // ignored while off
  Rig q;
  CHECK(q.ctl.set_channel_volume(Ch::Rear, 3) == 0);
}

static void test_status_extras() {
  Rig r(esphome_config());
  r.port.amp.digital_status = 0x01;
  r.port.amp.auto_standby = 1;
  r.power_on();
  Controller::Snapshot s = r.ctl.snapshot();
  CHECK(s.digital_signal == 0x01);
  CHECK(s.auto_standby == 1);
  CHECK(s.version_major == 1 && s.version_minor == 2 && s.version_patch == 3);
  CHECK(s.volume_rear == 21 && s.volume_center == 22 && s.volume_subwoofer == 23);

  // a change is noticed with the next poll, and published (the entities update from the callback)
  struct Counter {
    int calls = 0;
    static void cb(void *c) { static_cast<Counter *>(c)->calls++; }
  } counter;
  r.ctl.set_state_callback(&Counter::cb, &counter);
  r.ctl.poll();
  r.run();
  int calls = counter.calls;  // unchanged status: no notification
  r.port.amp.digital_status = 0x0C;
  r.ctl.poll();
  r.run();
  CHECK(r.ctl.snapshot().digital_signal == 0x0C);
  CHECK(counter.calls == calls + 1);
  r.port.amp.volume_sub = 9;
  r.ctl.poll();
  r.run();
  CHECK(r.ctl.snapshot().volume_subwoofer == 9);
  CHECK(counter.calls == calls + 2);
  r.port.amp.auto_standby = 0;
  r.ctl.poll();
  r.run();
  CHECK(r.ctl.snapshot().auto_standby == 0);
  CHECK(counter.calls == calls + 3);
}

static void test_readouts() {
  struct Counter {
    int calls = 0;
    static void cb(void *c) { static_cast<Counter *>(c)->calls++; }
  } counter;
  Rig r;
  CHECK(r.ctl.poll_readouts() == 0);  // off
  r.power_on();
  r.ctl.set_state_callback(&Counter::cb, &counter);
  CHECK(!r.ctl.snapshot().has_temperature && !r.ctl.snapshot().has_idle_time && !r.ctl.snapshot().has_input_gain);

  size_t before = r.tx().size();
  OpId id = r.ctl.poll_readouts();
  CHECK(id != 0);
  CHECK(r.ctl.poll_readouts() == 0);  // busy
  r.run();
  CHECK(r.state(id) == OpState::Ok);
  CHECK((Bytes(r.tx().begin() + before, r.tx().end()) == Bytes{0x25, 0x31, 0x2F}));  // temperature, idle time, gain
  Controller::Snapshot s = r.ctl.snapshot();
  CHECK(s.has_temperature && s.temperature[0] == 30 && s.temperature[1] == 31 && s.temperature[2] == 32);
  CHECK(s.has_idle_time && s.idle_time == 0x000102);
  CHECK(s.has_input_gain && s.input_gain == 0x010203);
  CHECK(counter.calls >= 1);

  // unchanged values do not notify again
  int calls = counter.calls;
  r.ctl.poll_readouts();
  r.run();
  CHECK(counter.calls == calls);

  // a change is noticed
  r.port.amp.temps[1] = 40;
  r.ctl.poll_readouts();
  r.run();
  CHECK(r.ctl.snapshot().temperature[1] == 40);
  CHECK(counter.calls == calls + 1);

  // the amplifier stops answering: the operation is fine, the old values stay
  r.port.amp.silent = true;
  OpId silent = r.ctl.poll_readouts();
  r.run();
  CHECK(r.state(silent) == OpState::Ok);
  CHECK(r.ctl.snapshot().temperature[1] == 40);
  r.port.amp.silent = false;

  // gone after power-off
  r.ctl.set_power(false);
  r.run();
  s = r.ctl.snapshot();
  CHECK(!s.has_temperature && !s.has_idle_time && !s.has_input_gain);
}

// ---------------------------------------------------------------------------
// settings per input
// ---------------------------------------------------------------------------

struct ProfileCounter {
  int calls = 0;
  static void cb(void *c) { static_cast<ProfileCounter *>(c)->calls++; }
};

static Config profile_config() {
  Config c;
  c.per_input_settings = true;
  return c;
}

// power on, and let the first status of the session pass (it only initializes the tracking)
static void power_on_and_settle(Rig &r) {
  r.power_on();
  r.ctl.poll();
  r.run();
}

static void test_volume_is_remembered_per_input() {
  Rig r(profile_config());
  ProfileCounter counter;
  r.ctl.set_profile_callback(&ProfileCounter::cb, &counter);
  r.power_on();
  CHECK((r.tx() == Bytes{0x34, 0x11, 0x39, 0x34}));  // probe, on, mute off, refresh for the profile
  CHECK(r.ctl.profile(2).has_volume && r.ctl.profile(2).volume == 20);  // input 3 was active: adopted
  CHECK(counter.calls == 1);
  r.ctl.poll();
  r.run();

  // volume on input 3 is learned from the next status
  r.ctl.set_volume(10);
  r.run();
  r.ctl.poll();
  r.run();
  CHECK(r.ctl.profile(2).volume == 10);

  // input 2 was never used: it adopts the current volume, which is not restored from anywhere
  OpId id = r.ctl.select_input(StatusActiveInput::INPUT_2);
  r.run();
  CHECK(r.state(id) == OpState::Ok);
  CHECK(r.port.amp.volume_all == 10);
  CHECK(r.ctl.profile(1).has_volume && r.ctl.profile(1).volume == 10);
  r.ctl.set_volume(30);
  r.run();
  r.ctl.poll();
  r.run();
  CHECK(r.ctl.profile(1).volume == 30);
  CHECK(r.ctl.profile(2).volume == 10);  // untouched

  // back to input 3: its own volume is restored, and the old one is not learned for it
  size_t frames = r.port.amp.frames_in.size();
  r.ctl.select_input(StatusActiveInput::INPUT_3);
  r.run();
  CHECK(r.port.amp.volume_all == 10);
  CHECK(r.port.amp.frames_in.size() == frames + 1);
  CHECK(r.ctl.profile(2).volume == 10);
  CHECK(r.ctl.profile(1).volume == 30);
  r.ctl.poll();
  r.run();
  CHECK(r.ctl.profile(2).volume == 10 && r.ctl.profile(1).volume == 30);

  // and forth again
  r.ctl.select_input(StatusActiveInput::INPUT_2);
  r.run();
  CHECK(r.port.amp.volume_all == 30);
  CHECK(r.ctl.volume_raw() == 30);
}

static void test_input_changed_with_the_remote_restores_the_volume() {
  Rig r(profile_config());
  r.port.amp.active_input = 1;  // input 2
  r.port.amp.volume_all = 30;
  power_on_and_settle(r);
  CHECK(r.ctl.profile(1).volume == 30);

  r.ctl.select_input(StatusActiveInput::INPUT_3);
  r.run();
  r.ctl.set_volume(10);
  r.run();
  r.ctl.poll();
  r.run();
  CHECK(r.ctl.profile(2).volume == 10);

  // somebody changes the input at the amplifier, the next poll notices it
  r.port.amp.active_input = 1;
  r.ctl.poll();
  r.run();
  CHECK(r.ctl.active_input() == 1);
  CHECK(r.port.amp.volume_all == 30);
  CHECK(r.ctl.profile(1).volume == 30 && r.ctl.profile(2).volume == 10);
}

static void test_volume_changed_with_the_remote_is_learned() {
  Rig r(profile_config());
  ProfileCounter counter;
  power_on_and_settle(r);
  r.ctl.set_profile_callback(&ProfileCounter::cb, &counter);
  r.port.amp.volume_all = 15;  // the remote
  r.ctl.poll();
  r.run();
  CHECK(r.ctl.profile(2).volume == 15);
  CHECK(counter.calls == 1);
  r.ctl.poll();  // unchanged: nothing to store
  r.run();
  CHECK(counter.calls == 1);
}

static void test_failed_restore_leaves_the_profiles_alone() {
  Rig r(profile_config());
  r.port.amp.active_input = 1;
  r.port.amp.volume_all = 30;
  power_on_and_settle(r);
  r.port.amp.active_input = 2;
  r.port.amp.volume_all = 12;
  r.ctl.poll();
  r.run();  // input 3 is new: adopts 12
  CHECK(r.ctl.profile(2).volume == 12);

  r.port.amp.ignore_status_writes = true;  // the restore write gets no answer
  r.port.amp.active_input = 1;              // back to input 2, whose volume would be 30
  size_t frames = r.port.amp.frames_in.size();
  r.ctl.poll();
  r.run();
  CHECK(r.port.amp.frames_in.size() == frames + 1);  // it was tried
  CHECK(r.port.amp.volume_all == 12);                 // but did not work
  CHECK(r.ctl.profile(1).volume == 30);               // the volume of the other input was not taken over
  CHECK(r.ctl.profile(2).volume == 12);
}

static void test_profiles_are_applied_after_power_on() {
  Rig r(profile_config());
  InputProfile profiles[NUM_INPUTS];
  profiles[2].has_volume = true;
  profiles[2].volume = 12;  // input 3, the active one of the fake amplifier
  profiles[4].has_volume = true;
  profiles[4].volume = 99;  // invalid, must be dropped
  r.ctl.set_profiles(profiles);
  CHECK(!r.ctl.profile(4).has_volume);
  size_t frames = r.port.amp.frames_in.size();
  r.power_on();
  CHECK(r.port.amp.frames_in.size() == frames + 1);
  CHECK(r.port.amp.volume_all == 12);
  CHECK(r.ctl.is_on() || r.ctl.powered());

  // later statuses do not read the restore as a change by someone else
  ProfileCounter counter;
  r.ctl.set_profile_callback(&ProfileCounter::cb, &counter);
  r.ctl.poll();
  r.run();
  r.ctl.poll();
  r.run();
  CHECK(counter.calls == 0);
  CHECK(r.ctl.profile(2).volume == 12);
}

static void test_first_status_of_a_session_only_initializes() {
  Rig r(profile_config());
  r.port.amp.active_input = 1;  // input 2 in the previous session
  r.port.amp.volume_all = 30;
  power_on_and_settle(r);
  r.ctl.set_power(false);
  r.run();

  // the amplifier comes back on input 3 with another volume; the restore at power-on is not answered
  r.port.amp.active_input = 2;
  r.port.amp.volume_all = 20;
  InputProfile profiles[NUM_INPUTS];
  for (size_t i = 0; i < NUM_INPUTS; i++)
    profiles[i] = r.ctl.profile(static_cast<uint8_t>(i));
  profiles[2].has_volume = true;
  profiles[2].volume = 12;
  r.ctl.set_profiles(profiles);
  r.port.amp.ignore_status_writes = true;
  r.power_on();
  size_t frames = r.port.amp.frames_in.size();
  CHECK(frames >= 1);  // the power-on restore was tried

  // the first poll must not read "input 2 -> input 3" from the previous session and try again
  r.ctl.poll();
  r.run();
  CHECK(r.port.amp.frames_in.size() == frames);
  CHECK(r.ctl.profile(2).volume == 12 && r.ctl.profile(1).volume == 30);
}

static void test_per_input_settings_off_changes_nothing() {
  Rig r;  // default Config
  power_on_and_settle(r);
  r.ctl.select_input(StatusActiveInput::INPUT_2);
  r.run();
  r.ctl.set_volume(30);
  r.run();
  r.ctl.select_input(StatusActiveInput::INPUT_3);
  r.run();
  CHECK(r.port.amp.volume_all == 30);  // stays, nothing restored
  CHECK(!r.ctl.profile(2).has_volume && !r.ctl.profile(1).has_volume);
}

static void test_auto_effect_is_remembered_per_input() {
  Config cfg = profile_config();
  Rig r(cfg);
  CHECK(!r.ctl.set_auto_effect_active_input(true));  // off: ignored
  r.port.amp.active_input = 2;                       // input 3: digital
  r.port.amp.digital_status = 0x01;                  // a 5.1 signal is reported
  r.port.amp.effects[2] = 2;                         // stored 4.1
  r.port.amp.effects[3] = 2;                         // input 4 as well
  power_on_and_settle(r);
  CHECK(!r.ctl.auto_effect_active());  // the Config default
  CHECK(!r.ctl.snapshot().auto_effect);

  ProfileCounter counter;
  r.ctl.set_profile_callback(&ProfileCounter::cb, &counter);
  CHECK(r.ctl.set_auto_effect_active_input(true));
  CHECK(r.ctl.auto_effect_active() && r.ctl.snapshot().auto_effect);
  CHECK(r.ctl.profile(2).has_auto_effect && r.ctl.profile(2).auto_effect);
  CHECK(counter.calls == 1);
  r.ctl.poll();
  r.run();
  CHECK(r.port.amp.effects[2] == 3);  // 5.1: none, for the input it is on for

  // another input has its own setting (not set: the default, off) and is left alone
  r.ctl.select_input(StatusActiveInput::INPUT_4);
  r.run();
  CHECK(!r.ctl.auto_effect_active() && !r.ctl.snapshot().auto_effect);
  r.ctl.poll();
  r.run();
  CHECK(r.port.amp.effects[3] == 2);

  // ... and back: it is on again
  r.ctl.select_input(StatusActiveInput::INPUT_3);
  r.run();
  CHECK(r.ctl.auto_effect_active());
  CHECK(r.ctl.set_auto_effect_active_input(false));
  CHECK(!r.ctl.auto_effect_active());

  // without per_input_settings the setting is general
  Rig g;
  CHECK(g.ctl.set_auto_effect_active_input(true));  // also while off
  CHECK(g.ctl.auto_effect_active());
}

// ---------------------------------------------------------------------------
// effects an input accepts
// ---------------------------------------------------------------------------

static Config restrict_config() {
  Config c;
  c.restrict_effects = true;
  return c;
}

static void test_select_effect_respects_the_rules() {
  Rig r(restrict_config());
  r.port.amp.active_input = 2;      // input 3: digital
  r.port.amp.digital_status = 0x00; // "not applicable"
  r.power_on();
  r.ctl.poll();
  r.run();
  size_t before = r.tx().size();
  CHECK(r.ctl.select_effect(StatusEffectType::EFFECT_4_1) == 0);  // effect disabled
  CHECK(r.ctl.select_effect(StatusEffectType::EFFECT_3D) == 0);
  r.run();
  CHECK(r.tx().size() == before);  // nothing was sent
  CHECK(r.ctl.select_effect(StatusEffectType::EFFECT_NONE) != 0);
  r.run();

  // "unknown" (0x0E): nothing usable arrives (a pause, a silent stream), every effect can be chosen in advance
  r.port.amp.digital_status = 0x0E;
  r.ctl.poll();
  r.run();
  for (StatusEffectType e : {StatusEffectType::EFFECT_4_1, StatusEffectType::EFFECT_3D, StatusEffectType::EFFECT_2_1,
                             StatusEffectType::EFFECT_NONE}) {
    OpId id = r.ctl.select_effect(e);
    CHECK(id != 0);
    r.run();
    CHECK(r.state(id) == OpState::Ok);
  }
  CHECK(r.port.amp.effects[2] == 3);  // the last one, "none"

  r.port.amp.digital_status = 0x01;  // 5.1: no effects
  r.ctl.poll();
  r.run();
  CHECK(r.ctl.select_effect(StatusEffectType::EFFECT_2_1) == 0);

  r.port.amp.digital_status = 0x0C;  // 2.0: effects are mandatory
  r.ctl.poll();
  r.run();
  CHECK(r.ctl.select_effect(StatusEffectType::EFFECT_NONE) == 0);
  OpId ok = r.ctl.select_effect(StatusEffectType::EFFECT_3D);
  CHECK(ok != 0);
  r.run();
  CHECK(r.state(ok) == OpState::Ok);
  CHECK(r.port.amp.effects[2] == 0);

  // analog inputs accept everything, whatever the signal field says
  r.ctl.select_input(StatusActiveInput::INPUT_2);
  r.run();
  r.port.amp.digital_status = 0x0E;
  r.ctl.poll();
  r.run();
  for (StatusEffectType e : {StatusEffectType::EFFECT_3D, StatusEffectType::EFFECT_2_1, StatusEffectType::EFFECT_4_1,
                             StatusEffectType::EFFECT_NONE})
    CHECK(r.ctl.select_effect(e) != 0);
  r.run();

  // off by default: nothing is refused
  Rig o;
  o.port.amp.active_input = 2;
  o.port.amp.digital_status = 0x0E;
  o.power_on();
  CHECK(o.ctl.select_effect(StatusEffectType::EFFECT_4_1) != 0);
}

static void test_reapplied_effects_follow_the_rules() {
  Config cfg = restrict_config();
  cfg.reapply_effect_on_power_on = true;
  cfg.reapply_effect_on_input_change = true;

  // power-on on a digital input WITHOUT a signal: the stored effect is sent unchanged, not replaced by "none"
  {
    Rig r(cfg);
    r.port.amp.cold_status_in_standby = true;
    r.port.amp.active_input = 2;
    r.port.amp.effects[2] = 2;
    r.port.amp.digital_status = 0x0E;
    r.power_on();
    CHECK((r.tx() == Bytes{0x34, 0x11, 0x39, 0x34, 0x15}));
  }
  // with a 5.1 signal the stored 4.1 is not allowed: none
  {
    Rig r(cfg);
    r.port.amp.cold_status_in_standby = true;
    r.port.amp.active_input = 2;
    r.port.amp.effects[2] = 2;
    r.port.amp.digital_status = 0x01;
    r.power_on();
    CHECK((r.tx() == Bytes{0x34, 0x11, 0x39, 0x34, 0x35}));
  }
  // with a 2.0 signal and "none" stored the effect is mandatory: 4.1
  {
    Rig r(cfg);
    r.port.amp.cold_status_in_standby = true;
    r.port.amp.active_input = 2;
    r.port.amp.effects[2] = 3;
    r.port.amp.digital_status = 0x0C;
    r.power_on();
    CHECK((r.tx() == Bytes{0x34, 0x11, 0x39, 0x34, 0x15}));
  }
  // after an input change: an analog input keeps its effect, a digital input without a signal too
  {
    Rig r(cfg);
    r.port.amp.digital_status = 0x0E;
    r.power_on();
    r.port.amp.effects[1] = 1;  // input 2: 2.1
    r.port.amp.effects[3] = 0;  // input 4: 3D stored
    size_t before = r.tx().size();
    r.ctl.select_input(StatusActiveInput::INPUT_2);
    r.run();
    CHECK((Bytes(r.tx().begin() + before, r.tx().end()) == Bytes{0x05, 0x34, 0x16}));
    before = r.tx().size();
    r.ctl.select_input(StatusActiveInput::INPUT_4);
    r.run();
    CHECK((Bytes(r.tx().begin() + before, r.tx().end()) == Bytes{0x04, 0x34, 0x14}));  // 3D stays
    // a 5.1 signal on a digital input: effects are not allowed, none
    r.port.amp.digital_status = 0x01;
    r.ctl.poll();
    r.run();
    before = r.tx().size();
    r.ctl.select_input(StatusActiveInput::INPUT_5);
    r.run();
    CHECK((Bytes(r.tx().begin() + before, r.tx().end()) == Bytes{0x06, 0x34, 0x35}));
  }
}

static void test_auto_effect_is_not_restricted() {
  Config cfg = restrict_config();
  cfg.auto_effect = true;
  Rig r(cfg);
  r.port.amp.active_input = 2;       // digital input 3
  r.port.amp.effects[2] = 0;         // 3D stored
  r.port.amp.digital_status = 0x0E;  // no signal
  r.power_on();
  r.ctl.poll();
  r.run();
  CHECK(r.port.amp.effects[2] == 2);  // 4.1 as in the sketch: ready for the next stream, not "none"
  r.port.amp.digital_status = 0x0C;   // a stereo stream starts
  r.ctl.poll();
  r.run();
  CHECK(r.port.amp.effects[2] == 2);
  size_t sent = r.tx().size();
  r.port.amp.digital_status = 0x0E;  // a pause: the signal is gone, nothing changes
  r.ctl.poll();
  r.run();
  CHECK(r.tx().size() == sent + 1);  // only the status request
  CHECK(r.port.amp.effects[2] == 2);
  r.port.amp.digital_status = 0x01;  // a film
  r.ctl.poll();
  r.run();
  CHECK(r.port.amp.effects[2] == 3);
  r.port.amp.digital_status = 0x0C;
  r.ctl.poll();
  r.run();
  CHECK(r.port.amp.effects[2] == 2);

  // an analog input: 4.1 unless 5.1
  r.ctl.select_input(StatusActiveInput::INPUT_2);
  r.run();
  r.port.amp.digital_status = 0x0E;
  r.port.amp.effects[1] = 0;
  r.ctl.poll();
  r.run();
  CHECK(r.port.amp.effects[1] == 2);
}

// ---------------------------------------------------------------------------
// volume jump limit
// ---------------------------------------------------------------------------

static Config jump_config(uint8_t jump) {
  Config c;
  c.max_volume_jump = jump;
  return c;
}

/// Lets the amplifier have `volume` and makes the core read it.
static void set_amp_volume(Rig &r, uint8_t volume) {
  r.port.amp.volume_all = volume;
  r.ctl.poll();
  r.run();
  CHECK(r.ctl.volume_raw() == volume);
}

static void test_volume_jump_limit() {
  Rig r(jump_config(9));
  r.power_on();
  set_amp_volume(r, 10);

  // a jump bigger than the limit is ignored: nothing is written and the call says so
  size_t before = r.tx().size();
  CHECK(r.ctl.set_volume(20) == 0);  // 10 steps
  CHECK(r.ctl.set_volume(43) == 0);  // e.g. a controller that suddenly sends 100 %
  CHECK(r.ctl.set_volume(255) == 0);
  r.run();
  CHECK(r.tx().size() == before);
  CHECK(r.port.amp.volume_all == 10);

  // exactly the limit goes through
  CHECK(r.ctl.set_volume(19) != 0);
  r.run();
  CHECK(r.port.amp.volume_all == 19);

  // decreasing is never limited
  CHECK(r.ctl.set_volume(2) != 0);
  r.run();
  CHECK(r.port.amp.volume_all == 2);

  // the next step is measured from the volume the amplifier has now
  CHECK(r.ctl.set_volume(12) == 0);  // 2 + 9 = 11
  CHECK(r.ctl.set_volume(11) != 0);
  r.run();
  CHECK(r.port.amp.volume_all == 11);

  // a drag in small steps passes although the total is far above the limit: every step is measured
  // from the one before it, which is still pending (nothing runs in between)
  set_amp_volume(r, 5);
  for (uint8_t v = 8; v <= 41; v = static_cast<uint8_t>(v + 3))
    CHECK(r.ctl.set_volume(v) != 0);
  r.run();
  CHECK(r.port.amp.volume_all == 41);

  // a controller that keeps sending the maximum cannot raise anything: it is never accepted
  set_amp_volume(r, 10);
  before = r.tx().size();
  for (int i = 0; i < 10; i++)
    CHECK(r.ctl.set_volume(43) == 0);
  r.run();
  CHECK(r.tx().size() == before);
  CHECK(r.port.amp.volume_all == 10);

  // the levels of the other channels are not limited
  CHECK(r.ctl.set_channel_volume(Controller::VolumeChannel::Rear, 40) != 0);
  CHECK(r.ctl.set_channel_volume(Controller::VolumeChannel::Subwoofer, 43) != 0);
  r.run();
  CHECK(r.port.amp.volume_rear == 40 && r.port.amp.volume_sub == 43);

  // neither are the relative steps
  set_amp_volume(r, 20);
  for (int i = 0; i < 3; i++) {
    CHECK(r.ctl.volume_step(true) != 0);
    r.run();
  }
  CHECK(r.port.amp.volume_all == 23);

  // a volume set at the amplifier itself is not touched
  r.port.amp.volume_all = 40;
  r.ctl.poll();
  r.run();
  CHECK(r.port.amp.volume_all == 40);
  CHECK(r.ctl.volume_raw() == 40);

  // no limit by default, and a limit of 0 means none
  Rig o;
  o.power_on();
  CHECK(o.ctl.set_volume(43) != 0);
  o.run();
  CHECK(o.port.amp.volume_all == 43);
  Rig z(jump_config(0));
  z.power_on();
  CHECK(z.ctl.set_volume(43) != 0);
  z.run();
  CHECK(z.port.amp.volume_all == 43);
}

static void test_volume_jump_does_not_limit_restored_volumes() {
  Config cfg = jump_config(9);
  cfg.per_input_settings = true;
  Rig r(cfg);
  InputProfile profiles[NUM_INPUTS];
  profiles[2].has_volume = true;
  profiles[2].volume = 40;  // far above what a single change may add
  r.ctl.set_profiles(profiles);
  r.power_on();  // input 3 is active: restored at power-on
  CHECK(r.port.amp.volume_all == 40);
  r.ctl.poll();
  r.run();

  // switching inputs with the commands of the core (the volume is not read in between, so input 3
  // keeps the 40 that is stored for it)
  r.port.amp.volume_all = 20;
  r.ctl.select_input(StatusActiveInput::INPUT_2);
  r.run();
  r.ctl.select_input(StatusActiveInput::INPUT_3);
  r.run();
  CHECK(r.port.amp.volume_all == 40);

  // switching with the remote: the next status shows another input (and adopts its volume)
  r.port.amp.volume_all = 20;
  r.port.amp.active_input = 1;  // input 2
  r.ctl.poll();
  r.run();
  r.port.amp.active_input = 2;  // back to input 3, its stored volume is restored
  r.ctl.poll();
  r.run();
  r.ctl.poll();
  r.run();
  CHECK(r.port.amp.volume_all == 40);
}

static void test_auto_effect_on_analog_input_ignores_a_stale_signal() {
  Config cfg;
  cfg.auto_effect = true;
  Rig r(cfg);
  r.port.amp.active_input = 1;       // input 2: analog
  r.port.amp.digital_status = 0x01;  // the field still shows 5.1 from the last digital input
  r.port.amp.effects[1] = 3;
  r.power_on();
  r.ctl.poll();
  r.run();
  CHECK(r.port.amp.effects[1] == 2);  // 4.1: not decoded, nothing to decode on an analog input

  // the same signal on a digital input is a real 5.1 stream
  r.ctl.select_input(StatusActiveInput::INPUT_3);
  r.port.amp.effects[2] = 2;
  r.run();
  r.ctl.poll();
  r.run();
  CHECK(r.port.amp.effects[2] == 3);
}

static void test_state_callback() {
  struct Counter {
    int calls = 0;
    static void cb(void *c) { static_cast<Counter *>(c)->calls++; }
  } counter;
  Rig r(esphome_config());
  r.ctl.set_state_callback(&Counter::cb, &counter);
  r.ctl.begin();
  int after_begin = counter.calls;
  r.power_on();
  CHECK(counter.calls > after_begin);
  CHECK(r.ctl.snapshot().on);

  int stable = counter.calls;
  for (int i = 0; i < 5; i++) {
    r.ctl.poll();
    r.run();
  }
  CHECK(counter.calls == stable);  // unchanged status does not notify

  r.port.amp.volume_all = 33;  // changed with the remote
  r.ctl.poll();
  r.run();
  CHECK(counter.calls == stable + 1);
  CHECK(r.ctl.snapshot().volume == 33);
}

static void test_auto_effect() {
  Config cfg = esphome_config();
  cfg.auto_effect = true;
  Rig r(cfg);
  r.power_on();
  r.port.amp.digital_status = 0x01;  // 5.1 digital signal
  r.port.amp.effects[2] = 2;         // 4.1 on the active input 3
  r.ctl.poll();
  r.run();
  CHECK(r.port.amp.effects[2] == 3);  // switched off
  size_t sent = r.tx().size();
  r.ctl.poll();
  r.run();
  CHECK(r.tx().size() == sent + 1);  // just the poll, no further effect command
  r.port.amp.digital_status = 0x0C;  // stereo
  r.ctl.poll();
  r.run();
  CHECK(r.port.amp.effects[2] == 2);  // back to 4.1
}

static void test_queue_is_empty_after_work() {
  Rig r(esphome_config());
  r.power_on();
  r.ctl.set_volume(12);
  r.ctl.set_muted(true);
  r.ctl.select_input(StatusActiveInput::INPUT_1);
  r.run();
  CHECK(!r.ctl.busy());
}

int main() {
  test_begin();
  test_power_on_default_config();
  test_power_on_esphome_config();
  test_set_power_is_idempotent();
  test_power_off();
  test_power_off_always_succeeds();
  test_power_on_probe_never_exceeds_two_requests();
  test_power_on_first_answer_corrupt();
  test_power_on_slow_answer();
  test_abort_marks_queued_operations_failed();
  test_slow_boot_with_boot_delay();
  test_volume_coalescing();
  test_volume_during_write_makes_new_write();
  test_volume_clamped();
  test_stale_status_is_not_written_back();
  test_recent_status_is_written_even_if_refresh_fails();
  test_control_is_ignored_while_off();
  test_commands_and_refresh();
  test_command_failure_drops_refresh();
  test_relative_volume_commands_are_not_repeated();
  test_command_timeout_and_attempts();
  test_command_echo_among_junk();
  test_stale_bytes_are_dropped_before_sending();
  test_wrong_echo_is_ignored();
  test_status_request_and_junk();
  test_status_byte_by_byte();
  test_bad_checksum_retry();
  test_poll_failures_and_recovery();
  test_poll_only_when_idle();
  test_queue_overflow_is_atomic();
  test_clock_rollover();
  test_trace_hooks();
  test_raw_requests();
  test_requests_with_echo_in_front_of_the_frame();
  test_raw_write_status_slot();
  test_speaker_test();
  test_mute_tracking();
  test_mute_command_with_refresh_keeps_state();
  test_save_settings_on_change();
  test_reapply_effect_after_power_on();
  test_reapply_effect_after_input_change();
  test_channel_volumes();
  test_status_extras();
  test_readouts();
  test_volume_is_remembered_per_input();
  test_input_changed_with_the_remote_restores_the_volume();
  test_volume_changed_with_the_remote_is_learned();
  test_failed_restore_leaves_the_profiles_alone();
  test_profiles_are_applied_after_power_on();
  test_first_status_of_a_session_only_initializes();
  test_per_input_settings_off_changes_nothing();
  test_auto_effect_is_remembered_per_input();
  test_select_effect_respects_the_rules();
  test_reapplied_effects_follow_the_rules();
  test_auto_effect_is_not_restricted();
  test_volume_jump_limit();
  test_volume_jump_does_not_limit_restored_volumes();
  test_auto_effect_on_analog_input_ignores_a_stale_signal();
  test_state_callback();
  test_auto_effect();
  test_queue_is_empty_after_work();
  if (failures == 0)
    std::printf("core: all tests passed\n");
  return failures == 0 ? 0 : 1;
}
