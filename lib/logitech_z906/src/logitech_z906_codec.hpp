#pragma once

// Framework independent helpers for the Z906 serial protocol: checksums,
// response frame reassembly and value mappings. No Arduino/ESPHome dependency.

#include <cstddef>
#include <cstdint>

#include "logitech_z906_protocol.hpp"

namespace z906lib {

// ---------------------------------------------------------------------------
// Checksum: the 8-bit sum of all bytes from message_type (index 1) up to and
// including the checksum byte must be 0.
// ---------------------------------------------------------------------------

inline uint8_t frame_sum(const uint8_t *data, size_t len) {
  uint8_t sum = 0;
  for (size_t i = 1; i < len; i++) {
    sum = static_cast<uint8_t>(sum + data[i]);
  }
  return sum;
}

inline bool frame_checksum_ok(const uint8_t *data, size_t len) { return len >= 2 && frame_sum(data, len) == 0; }

/// Writes the checksum into the last byte of the frame.
inline void frame_fill_checksum(uint8_t *data, size_t len) {
  data[len - 1] = 0;
  data[len - 1] = static_cast<uint8_t>(0u - frame_sum(data, len));
}

// ---------------------------------------------------------------------------
// Type byte and size of the response frames, taken from the protocol structs.
// ---------------------------------------------------------------------------

template <typename T>
struct FrameSpec {
  static constexpr uint8_t type = T{}.message_type;
  static constexpr size_t size = sizeof(T);
};

// ---------------------------------------------------------------------------
// Incremental reader for one 0xAA-framed response. Bytes before the start byte
// (or frames of an unexpected type) are skipped.
// ---------------------------------------------------------------------------

class FrameReader {
 public:
  enum class Result { Incomplete, Complete, BadChecksum };

  static constexpr size_t MAX_FRAME = 32;

  void reset(uint8_t expected_type, size_t expected_size) {
    type_ = expected_type;
    size_ = expected_size > MAX_FRAME ? MAX_FRAME : expected_size;
    len_ = 0;
  }

  Result feed(uint8_t byte) {
    if (len_ == 0) {
      if (byte == FRAME_START)
        buf_[len_++] = byte;
      return Result::Incomplete;
    }
    if (len_ == 1 && byte != type_) {
      // not the frame we are waiting for; the byte itself may start a new one
      len_ = 0;
      if (byte == FRAME_START)
        buf_[len_++] = byte;
      return Result::Incomplete;
    }
    buf_[len_++] = byte;
    if (len_ < size_)
      return Result::Incomplete;
    if (frame_checksum_ok(buf_, len_))
      return Result::Complete;
    len_ = 0;
    return Result::BadChecksum;
  }

  /// Valid after feed() returned COMPLETE.
  const uint8_t *data() const { return buf_; }
  size_t size() const { return size_; }

 private:
  uint8_t buf_[MAX_FRAME] = {};
  uint8_t type_ = 0;
  size_t size_ = 0;
  size_t len_ = 0;
};

// ---------------------------------------------------------------------------
// Value mappings
// ---------------------------------------------------------------------------

/// Volume 0.0 - 1.0 -> amplifier volume 0 - 43
inline uint8_t volume_to_raw(float volume) {
  if (!(volume > 0.0f))
    return 0;
  if (volume >= 1.0f)
    return MAX_VOLUME;
  return static_cast<uint8_t>(volume * MAX_VOLUME + 0.5f);
}

inline float raw_to_volume(uint8_t raw) {
  if (raw > MAX_VOLUME)
    raw = MAX_VOLUME;
  return static_cast<float>(raw) / static_cast<float>(MAX_VOLUME);
}

/// Volume in percent (0 - 100) <-> amplifier steps (0 - 43): 100 % is the highest volume.
inline uint8_t percent_to_raw(float percent) {
  if (!(percent > 0.0f))
    return 0;
  if (percent >= 100.0f)
    return MAX_VOLUME;
  return static_cast<uint8_t>(percent * MAX_VOLUME / 100.0f + 0.5f);
}

inline float raw_to_percent(uint8_t raw) {
  if (raw > MAX_VOLUME)
    raw = MAX_VOLUME;
  return static_cast<float>(raw) * 100.0f / static_cast<float>(MAX_VOLUME);
}

/// The inputs 3, 4 and 5 are the digital ones (decode light of the console).
inline constexpr bool is_digital_input(StatusActiveInput input) {
  return input == StatusActiveInput::INPUT_3 || input == StatusActiveInput::INPUT_4 ||
         input == StatusActiveInput::INPUT_5;
}

constexpr size_t NUM_INPUTS = 6;
constexpr size_t NUM_EFFECTS = 4;

// Option order == StatusActiveInput value (0-5), NOT the SET_INPUT_* command value.
inline constexpr const char *INPUT_OPTIONS[NUM_INPUTS] = {"1", "2", "3", "4", "5", "AUX"};
// Option order is only for display, see effect_from_index().
inline constexpr const char *EFFECT_OPTIONS[NUM_EFFECTS] = {"3D", "4.1", "2.1", "None"};

inline Command input_command(StatusActiveInput input) {
  switch (input) {
    case StatusActiveInput::INPUT_1:
      return Command::SET_INPUT_1;
    case StatusActiveInput::INPUT_2:
      return Command::SET_INPUT_2;
    case StatusActiveInput::INPUT_3:
      return Command::SET_INPUT_3;
    case StatusActiveInput::INPUT_4:
      return Command::SET_INPUT_4;
    case StatusActiveInput::INPUT_5:
      return Command::SET_INPUT_5;
    case StatusActiveInput::INPUT_AUX:
    default:
      return Command::SET_INPUT_AUX;
  }
}

inline Command effect_command(StatusEffectType effect) {
  switch (effect) {
    case StatusEffectType::EFFECT_3D:
      return Command::SET_EFFECT_3D;
    case StatusEffectType::EFFECT_2_1:
      return Command::SET_EFFECT_21;
    case StatusEffectType::EFFECT_4_1:
      return Command::SET_EFFECT_41;
    case StatusEffectType::EFFECT_NONE:
    default:
      return Command::SET_EFFECT_DISABLED;
  }
}

/// Index into EFFECT_OPTIONS -> effect
inline StatusEffectType effect_from_index(size_t index) {
  switch (index) {
    case 0:
      return StatusEffectType::EFFECT_3D;
    case 1:
      return StatusEffectType::EFFECT_4_1;
    case 2:
      return StatusEffectType::EFFECT_2_1;
    default:
      return StatusEffectType::EFFECT_NONE;
  }
}

/// effect -> index into EFFECT_OPTIONS
inline size_t effect_to_index(StatusEffectType effect) {
  switch (effect) {
    case StatusEffectType::EFFECT_3D:
      return 0;
    case StatusEffectType::EFFECT_4_1:
      return 1;
    case StatusEffectType::EFFECT_2_1:
      return 2;
    case StatusEffectType::EFFECT_NONE:
    default:
      return 3;
  }
}

/// The status frame stores the effect per input in the order 4, 5, 2, AUX, 1, 3.
/// `input` is a StatusActiveInput value (0-5).
inline uint8_t effect_raw_for_input(const StatusResponse &status, uint8_t input) {
  switch (static_cast<StatusActiveInput>(input)) {
    case StatusActiveInput::INPUT_1:
      return status.input_1_effect;
    case StatusActiveInput::INPUT_2:
      return status.input_2_effect;
    case StatusActiveInput::INPUT_3:
      return status.input_3_effect;
    case StatusActiveInput::INPUT_4:
      return status.input_4_effect;
    case StatusActiveInput::INPUT_5:
      return status.input_5_effect;
    case StatusActiveInput::INPUT_AUX:
    default:
      return status.input_aux_effect;
  }
}

// ---------------------------------------------------------------------------
// Which effects an input accepts
//
// There is no table of inputs and effects, effects which do not fit the selected input have not been
// tested. What is known is the behaviour of the digital inputs 3, 4 and 5 (the "decode" light of the
// console): with a 5.1 signal there are no effects, with a 2.0 signal effects are mandatory, and
// without a signal the effect is disabled; the console updates the effect when that state changes.
// For the inputs 1, 2 and AUX nothing is documented, so every effect is allowed there. The status field
// "unknown" (0x0E) is what the amplifier reports while nothing usable arrives (a pause, a silent stream);
// the effect that is stored stays in place then and the amplifier accepted 4.1 in that state when it was
// tried, so the rule does not restrict anything there. It only restricts where the signal is known.
//
// THIS RULE MAY BE INCOMPLETE. python_interface/python_interface.py of this repository uses this same
// rule; tests/test_python_interface.py compares the two.
// ---------------------------------------------------------------------------

/// Bit of an effect in the masks below.
inline constexpr uint8_t effect_bit(StatusEffectType effect) {
  return static_cast<uint8_t>(1u << static_cast<uint8_t>(effect));
}

inline constexpr uint8_t ALL_EFFECTS = 0x0F;

/// Mask of the effects `input` accepts, given the digital signal the amplifier reports.
inline uint8_t allowed_effects(StatusActiveInput input, uint8_t digital_signal) {
  switch (input) {
    case StatusActiveInput::INPUT_3:
    case StatusActiveInput::INPUT_4:
    case StatusActiveInput::INPUT_5:
      if (digital_signal == static_cast<uint8_t>(AmplifierDigitalStatus::DETECTED_20))
        return static_cast<uint8_t>(effect_bit(StatusEffectType::EFFECT_3D) | effect_bit(StatusEffectType::EFFECT_2_1) |
                                    effect_bit(StatusEffectType::EFFECT_4_1));  // effects are mandatory
      if (digital_signal == static_cast<uint8_t>(AmplifierDigitalStatus::UNKNOWN))
        return ALL_EFFECTS;  // nothing usable arrives: the effect can be chosen in advance
      // 5.1 signal (no effects), "not applicable" and values that are not known (effect disabled)
      return effect_bit(StatusEffectType::EFFECT_NONE);
    default:
      return ALL_EFFECTS;
  }
}

/// `wanted` if the mask allows it, otherwise "none", then 4.1 (all speakers), then the first allowed one.
inline StatusEffectType coerce_effect(uint8_t allowed_mask, StatusEffectType wanted) {
  if (allowed_mask & effect_bit(wanted))
    return wanted;
  if (allowed_mask & effect_bit(StatusEffectType::EFFECT_NONE))
    return StatusEffectType::EFFECT_NONE;
  if (allowed_mask & effect_bit(StatusEffectType::EFFECT_4_1))
    return StatusEffectType::EFFECT_4_1;
  if (allowed_mask & effect_bit(StatusEffectType::EFFECT_3D))
    return StatusEffectType::EFFECT_3D;
  if (allowed_mask & effect_bit(StatusEffectType::EFFECT_2_1))
    return StatusEffectType::EFFECT_2_1;
  return wanted;  // empty mask, nothing to choose from
}

/// True for the relative volume commands. They must not be repeated: if only the
/// echo got lost, the amplifier already acted and a retry would step twice.
inline bool is_relative_volume_command(Command c) {
  const uint8_t v = static_cast<uint8_t>(c);
  return v >= static_cast<uint8_t>(Command::VOLUME_ALL_UP) && v <= static_cast<uint8_t>(Command::VOLUME_REAR_DOWN);
}

}  // namespace z906lib
