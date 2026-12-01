// Host-side tests for the framework-independent parts of the ESPHome component.
// Build & run:  tests/run_tests.sh

#include <cstdio>
#include <initializer_list>
#include <cstdlib>
#include <cstring>

#include "../lib/logitech_z906/src/logitech_z906_codec.hpp"

using namespace z906lib;

static int failures = 0;
#define CHECK(cond)                                               \
  do {                                                            \
    if (!(cond)) {                                                \
      std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); \
      failures++;                                                 \
    }                                                             \
  } while (0)

// build a valid status frame the way the amplifier sends it
static StatusResponse make_status() {
  StatusResponse s{};
  s.volume_all = 20;
  s.volume_rear = 21;
  s.volume_center = 22;
  s.volume_subwoofer = 23;
  s.active_input = 2;
  s.mute_state = 1;
  s.input_4_effect = 0;
  s.input_5_effect = 1;
  s.input_2_effect = 2;
  s.input_aux_effect = 3;
  s.input_1_effect = 1;
  s.input_3_effect = 2;
  frame_fill_checksum(reinterpret_cast<uint8_t *>(&s), sizeof(s));
  return s;
}

static FrameReader::Result feed_all(FrameReader &r, const uint8_t *data, size_t len) {
  FrameReader::Result res = FrameReader::Result::Incomplete;
  for (size_t i = 0; i < len; i++) {
    res = r.feed(data[i]);
    if (res != FrameReader::Result::Incomplete)
      return res;
  }
  return res;
}

static void test_checksum() {
  auto s = make_status();
  auto *b = reinterpret_cast<uint8_t *>(&s);
  CHECK(frame_checksum_ok(b, sizeof(s)));
  b[5] ^= 0x01;
  CHECK(!frame_checksum_ok(b, sizeof(s)));
  // the checksum written by the Arduino class (LogitechZ906::sendRequest): 0xFF - sum + 1
  auto t = make_status();
  auto *tb = reinterpret_cast<uint8_t *>(&t);
  uint8_t legacy = static_cast<uint8_t>(0xFF - frame_sum(tb, sizeof(t) - 1) + 1);
  CHECK(legacy == tb[sizeof(t) - 1]);
}

static void test_frame_reader() {
  auto s = make_status();
  auto *b = reinterpret_cast<const uint8_t *>(&s);
  FrameReader r;

  // clean frame
  r.reset(0x0A, STATUS_RESPONSE_SIZE);
  CHECK(feed_all(r, b, sizeof(s)) == FrameReader::Result::Complete);
  StatusResponse out{};
  std::memcpy(&out, r.data(), sizeof(out));
  CHECK(out.volume_all == 20 && out.active_input == 2 && out.mute_state == 1);

  // junk (including a lone 0xAA with the wrong type) before the frame
  const uint8_t junk[] = {0x00, 0x34, 0xAA, 0x01, 0xAA};
  r.reset(0x0A, STATUS_RESPONSE_SIZE);
  CHECK(feed_all(r, junk, sizeof(junk)) == FrameReader::Result::Incomplete);
  // the trailing 0xAA of the junk is itself a start byte, so feed the rest of a frame
  CHECK(feed_all(r, b + 1, sizeof(s) - 1) == FrameReader::Result::Complete);

  // bad checksum
  auto bad = make_status();
  reinterpret_cast<uint8_t *>(&bad)[sizeof(bad) - 1] ^= 0xFF;
  r.reset(0x0A, STATUS_RESPONSE_SIZE);
  CHECK(feed_all(r, reinterpret_cast<uint8_t *>(&bad), sizeof(bad)) == FrameReader::Result::BadChecksum);

  // truncated frame stays incomplete
  r.reset(0x0A, STATUS_RESPONSE_SIZE);
  CHECK(feed_all(r, b, sizeof(s) - 1) == FrameReader::Result::Incomplete);
  CHECK(r.feed(b[sizeof(s) - 1]) == FrameReader::Result::Complete);

  // frame of an unexpected type is skipped
  const uint8_t other[] = {0xAA, 0x0C, 0x05, 0x00, 0x20, 0x21, 0x22, 0x00, 0x00};
  r.reset(0x0A, STATUS_RESPONSE_SIZE);
  CHECK(feed_all(r, other, sizeof(other)) == FrameReader::Result::Incomplete);
  CHECK(feed_all(r, b, sizeof(s)) == FrameReader::Result::Complete);

  // 5 byte answer to a status write: AA FF xx yy checksum
  uint8_t ack[5] = {0xAA, 0xFF, 0x01, 0x02, 0x00};
  frame_fill_checksum(ack, sizeof(ack));
  r.reset(0xFF, SET_STATUS_RESPONSE_SIZE);
  CHECK(feed_all(r, ack, sizeof(ack)) == FrameReader::Result::Complete);

  // temperature frame
  TemperatureResponse t{};
  t.temperature_1 = 30;
  t.temperature_2 = 31;
  t.temperature_3 = 32;
  frame_fill_checksum(reinterpret_cast<uint8_t *>(&t), sizeof(t));
  r.reset(0x0C, TEMPERATURE_RESPONSE_SIZE);
  CHECK(feed_all(r, reinterpret_cast<uint8_t *>(&t), sizeof(t)) == FrameReader::Result::Complete);
}

static void test_frame_spec() {
  // type byte and size come straight from the protocol structs
  static_assert(FrameSpec<StatusResponse>::type == 0x0A && FrameSpec<StatusResponse>::size == 24);
  static_assert(FrameSpec<SetStatusResponse>::type == 0xFF && FrameSpec<SetStatusResponse>::size == 5);
  static_assert(FrameSpec<TemperatureResponse>::type == 0x0C && FrameSpec<TemperatureResponse>::size == 9);
  static_assert(FrameSpec<InputGainResponse>::type == 0x08 && FrameSpec<InputGainResponse>::size == 7);
  static_assert(FrameSpec<IdleTimeResponse>::type == 0x0F && FrameSpec<IdleTimeResponse>::size == 7);
  CHECK(FRAME_START == 0xAA);
  CHECK(MAX_VOLUME == 43);
}

static void test_relative_volume_commands() {
  CHECK(is_relative_volume_command(Command::VOLUME_ALL_UP));
  CHECK(is_relative_volume_command(Command::VOLUME_ALL_DOWN));
  CHECK(is_relative_volume_command(Command::VOLUME_SUBWOOFER_UP));
  CHECK(is_relative_volume_command(Command::VOLUME_REAR_DOWN));
  CHECK(!is_relative_volume_command(Command::SET_POWER_ON));
  CHECK(!is_relative_volume_command(Command::SET_INPUT_AUX));  // 0x07, just below the range
  CHECK(!is_relative_volume_command(Command::SET_POWER_OFF));  // 0x10, just above the range
}

static void test_effect_rules() {
  const uint8_t none = effect_bit(StatusEffectType::EFFECT_NONE);
  const uint8_t fx = static_cast<uint8_t>(effect_bit(StatusEffectType::EFFECT_3D) |
                                          effect_bit(StatusEffectType::EFFECT_2_1) |
                                          effect_bit(StatusEffectType::EFFECT_4_1));
  static_assert(effect_bit(StatusEffectType::EFFECT_3D) == 1 && effect_bit(StatusEffectType::EFFECT_2_1) == 2 &&
                effect_bit(StatusEffectType::EFFECT_4_1) == 4 && effect_bit(StatusEffectType::EFFECT_NONE) == 8);
  const uint8_t signals[] = {0x00, 0x01, 0x0C, 0x0E, 0x42};
  // inputs 1, 2 and AUX accept every effect, whatever the (unreliable) signal field says
  for (StatusActiveInput in : {StatusActiveInput::INPUT_1, StatusActiveInput::INPUT_2, StatusActiveInput::INPUT_AUX})
    for (uint8_t sig : signals)
      CHECK(allowed_effects(in, sig) == ALL_EFFECTS);
  // the digital inputs follow the decode state
  for (StatusActiveInput in : {StatusActiveInput::INPUT_3, StatusActiveInput::INPUT_4, StatusActiveInput::INPUT_5}) {
    CHECK(allowed_effects(in, 0x01) == none);  // 5.1: no effects
    CHECK(allowed_effects(in, 0x0C) == fx);    // 2.0: effects are mandatory
    CHECK(allowed_effects(in, 0x00) == none);  // not applicable
    CHECK(allowed_effects(in, 0x0E) == ALL_EFFECTS);  // "unknown": nothing usable arrives, nothing is restricted
    CHECK(allowed_effects(in, 0x42) == none);
  }

  // coercing
  const StatusEffectType all[] = {StatusEffectType::EFFECT_3D, StatusEffectType::EFFECT_2_1,
                                  StatusEffectType::EFFECT_4_1, StatusEffectType::EFFECT_NONE};
  for (StatusEffectType e : all)
    CHECK(coerce_effect(ALL_EFFECTS, e) == e);  // everything allowed: unchanged
  for (StatusEffectType e : all)
    CHECK(coerce_effect(none, e) == StatusEffectType::EFFECT_NONE);
  CHECK(coerce_effect(fx, StatusEffectType::EFFECT_NONE) == StatusEffectType::EFFECT_4_1);  // mandatory: all speakers
  CHECK(coerce_effect(fx, StatusEffectType::EFFECT_3D) == StatusEffectType::EFFECT_3D);
  CHECK(coerce_effect(fx, StatusEffectType::EFFECT_2_1) == StatusEffectType::EFFECT_2_1);
  CHECK(coerce_effect(effect_bit(StatusEffectType::EFFECT_2_1), StatusEffectType::EFFECT_NONE) ==
        StatusEffectType::EFFECT_2_1);
  CHECK(coerce_effect(0, StatusEffectType::EFFECT_4_1) == StatusEffectType::EFFECT_4_1);
}

static void test_percent_volume() {
  CHECK(percent_to_raw(0.0f) == 0);
  CHECK(percent_to_raw(-5.0f) == 0);
  CHECK(percent_to_raw(100.0f) == 43);
  CHECK(percent_to_raw(250.0f) == 43);  // never above the scale
  CHECK(percent_to_raw(50.0f) == 22);   // 21.5 rounds up
  CHECK(percent_to_raw(1.0f) == 0);
  CHECK(percent_to_raw(2.0f) == 1);
  for (uint8_t raw = 0; raw <= 43; raw++)
    CHECK(percent_to_raw(raw_to_percent(raw)) == raw);  // lossless round trip
  CHECK(raw_to_percent(43) == 100.0f);
  CHECK(raw_to_percent(200) == 100.0f);  // above the scale shows as 100 %
  CHECK(raw_to_percent(0) == 0.0f);

  CHECK(is_digital_input(StatusActiveInput::INPUT_3) && is_digital_input(StatusActiveInput::INPUT_4) &&
        is_digital_input(StatusActiveInput::INPUT_5));
  CHECK(!is_digital_input(StatusActiveInput::INPUT_1) && !is_digital_input(StatusActiveInput::INPUT_2) &&
        !is_digital_input(StatusActiveInput::INPUT_AUX));
}

static void test_volume() {
  CHECK(volume_to_raw(0.0f) == 0);
  CHECK(volume_to_raw(-1.0f) == 0);
  CHECK(volume_to_raw(1.0f) == 43);
  CHECK(volume_to_raw(2.0f) == 43);
  CHECK(volume_to_raw(0.5f) == 22);  // 21.5 rounds up
  for (uint8_t raw = 0; raw <= 43; raw++)
    CHECK(volume_to_raw(raw_to_volume(raw)) == raw);  // lossless round trip
  CHECK(raw_to_volume(200) == 1.0f);
}

static void test_input_effect_tables() {
  // StatusActiveInput order != command value order
  CHECK(input_command(StatusActiveInput::INPUT_1) == Command::SET_INPUT_1);
  CHECK(input_command(StatusActiveInput::INPUT_2) == Command::SET_INPUT_2);
  CHECK(input_command(StatusActiveInput::INPUT_3) == Command::SET_INPUT_3);
  CHECK(input_command(StatusActiveInput::INPUT_4) == Command::SET_INPUT_4);
  CHECK(input_command(StatusActiveInput::INPUT_5) == Command::SET_INPUT_5);
  CHECK(input_command(StatusActiveInput::INPUT_AUX) == Command::SET_INPUT_AUX);
  CHECK(static_cast<uint8_t>(Command::SET_INPUT_2) == 0x05);  // not 0x03

  CHECK(effect_command(StatusEffectType::EFFECT_3D) == Command::SET_EFFECT_3D);
  CHECK(effect_command(StatusEffectType::EFFECT_4_1) == Command::SET_EFFECT_41);
  CHECK(effect_command(StatusEffectType::EFFECT_2_1) == Command::SET_EFFECT_21);
  CHECK(effect_command(StatusEffectType::EFFECT_NONE) == Command::SET_EFFECT_DISABLED);

  // select option index <-> effect, must round trip and match EFFECT_OPTIONS
  for (size_t i = 0; i < NUM_EFFECTS; i++)
    CHECK(effect_to_index(effect_from_index(i)) == i);
  CHECK(std::strcmp(EFFECT_OPTIONS[effect_to_index(StatusEffectType::EFFECT_4_1)], "4.1") == 0);
  CHECK(std::strcmp(EFFECT_OPTIONS[effect_to_index(StatusEffectType::EFFECT_2_1)], "2.1") == 0);
  CHECK(std::strcmp(EFFECT_OPTIONS[effect_to_index(StatusEffectType::EFFECT_3D)], "3D") == 0);
  CHECK(std::strcmp(EFFECT_OPTIONS[effect_to_index(StatusEffectType::EFFECT_NONE)], "None") == 0);

  // per-input effect lives in the odd field order 4, 5, 2, AUX, 1, 3
  auto s = make_status();                  // 4:0 5:1 2:2 aux:3 1:1 3:2
  CHECK(effect_raw_for_input(s, 0) == 1);  // input 1
  CHECK(effect_raw_for_input(s, 1) == 2);  // input 2
  CHECK(effect_raw_for_input(s, 2) == 2);  // input 3
  CHECK(effect_raw_for_input(s, 3) == 0);  // input 4
  CHECK(effect_raw_for_input(s, 4) == 1);  // input 5
  CHECK(effect_raw_for_input(s, 5) == 3);  // AUX
}

int main() {
  test_checksum();
  test_frame_reader();
  test_frame_spec();
  test_relative_volume_commands();
  test_effect_rules();
  test_percent_volume();
  test_volume();
  test_input_effect_tables();
  if (failures == 0)
    std::printf("all tests passed\n");
  return failures == 0 ? 0 : 1;
}
