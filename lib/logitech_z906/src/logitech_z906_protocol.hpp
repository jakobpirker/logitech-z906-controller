#pragma once

#include <cstddef>
#include <cstdint>

namespace z906lib {

constexpr int BAUD_RATE = 57600;
constexpr uint8_t FRAME_START = 0xAA;  // first byte of every multi-byte frame
constexpr uint8_t MAX_VOLUME = 43;     // highest value of the volume fields

/**
 * @brief Possible serial commands for setting various states on the device.
 */
enum class Command : uint8_t {
  SET_INPUT_1 = 0x02,
  SET_INPUT_2 = 0x05,
  SET_INPUT_3 = 0x03,
  SET_INPUT_4 = 0x04,
  SET_INPUT_5 = 0x06,
  SET_INPUT_AUX = 0x07,
  VOLUME_ALL_UP = 0x08,
  VOLUME_ALL_DOWN = 0x09,
  VOLUME_SUBWOOFER_UP = 0x0A,
  VOLUME_SUBWOOFER_DOWN = 0x0B,
  VOLUME_CENTER_UP = 0x0C,
  VOLUME_CENTER_DOWN = 0x0D,
  VOLUME_REAR_UP = 0x0E,
  VOLUME_REAR_DOWN = 0x0F,
  SET_POWER_OFF = 0x10,
  SET_POWER_ON = 0x11,
  SET_EFFECT_3D = 0x14,
  SET_EFFECT_41 = 0x15,
  SET_EFFECT_21 = 0x16,
  SET_EFFECT_DISABLED = 0x35,
  SET_HEADPHONES = 0x3F,
  SAVE_SETTINGS = 0x36,
  SET_MUTE_ON = 0x38,
  SET_MUTE_OFF = 0x39,
  START_SPEAKER_TEST = 0x22,  // blocks inputs, requires TODO
  STOP_SPEAKER_TEST = 0x33,   // unblocks inputs, requires TODO
  RESET_IDLE_TIME = 0x30,
  UNKNOWN_REQ = 0x37
};

/**
 * @brief Serial commands used for requests with multiple bytes as answer.
 */
enum class Request : uint8_t {
  INPUT_GAIN = 0x2F,   //  returns 8 bytes: echo of the request, then the 7 byte frame
  TEMPERATURE = 0x25,  //  returns 10 bytes: echo of the request, then the 9 byte frame
  IDLE_TIME = 0x31,    //  returns 8 bytes: echo of the request, then the 7 byte frame
  STATUS = 0x34        //  returns the 24 byte frame, without an echo
};

/**
 * @brief Codes for input_<number>_effect in StatusResponse.
 */
enum class StatusEffectType : uint8_t {
  EFFECT_3D = 0x00,
  EFFECT_2_1 = 0x01,
  EFFECT_4_1 = 0x02,
  EFFECT_NONE = 0x03
};

/**
 * @brief Codes for active_input in StatusResponse.
 */
enum class StatusActiveInput : uint8_t {
  INPUT_1 = 0x00,
  INPUT_2 = 0x01,
  INPUT_3 = 0x02,
  INPUT_4 = 0x03,
  INPUT_5 = 0x04,
  INPUT_AUX = 0x05
};

/**
 * @brief Codes for digital_signal_status in StatusResponse.
 */
enum class AmplifierDigitalStatus : uint8_t {
  NOT_APPLICABLE = 0x00,
  DETECTED_51 = 0x01,
  DETECTED_20 = 0x0C,
  UNKNOWN = 0x0E
};

/**
 * @brief Codes for the speaker test.
 */
enum class TestSpeaker : uint8_t {
  NONE = 0x00,
  ALL = 0xFF,
  // those don't seem to work as expected
  FRONT_RIGHT = 0x01,
  FRONT_LEFT = 0x10,
  REAR_RIGHT = 0x02,
  REAR_LEFT = 0x08,
  CENTER = 0x04,
  SUBWOOFER = 0x20
};

/**
 * @brief Expected structure of the packet received for Request::STATUS.
 * All fields are explicitly uint8_t and trivial copyable.
 */
struct StatusResponse {
  uint8_t message_start = 0xAA;
  uint8_t message_type = 0x0A;
  uint8_t remaining_length = 0x14;  // remaining bytes excluding checksum
  uint8_t volume_all;               // 0 to 43
  uint8_t volume_rear;              // 0 to 43
  uint8_t volume_center;            // 0 to 43
  uint8_t volume_subwoofer;         // 0 to 43
  uint8_t active_input;             // 0 to 5
  uint8_t mute_state;               // 0 = off, 1 = on
  uint8_t input_4_effect;           // see StatusEffectType
  uint8_t input_5_effect;           // see StatusEffectType
  uint8_t input_2_effect;           // see StatusEffectType
  uint8_t input_aux_effect;         // see StatusEffectType
  uint8_t input_1_effect;           // see StatusEffectType
  uint8_t input_3_effect;           // see StatusEffectType
  uint8_t digital_signal_status;    // see AmplifierDigitalStatus
  uint8_t signal_status;            // ?
  uint8_t version_major;            // major version
  uint8_t version_minor;            // minor version
  uint8_t version_patch;            // patch version
  uint8_t standby_state;            // 0 = on, 1 = standby
  uint8_t zero_1 = 0x00;
  uint8_t auto_standby_state;  // 0 = enabled, 1 = disabled
  uint8_t checksum;  // see LogitechZ906::calculateChecksum for details
};

// necessary for safely using memcpy between byte arrays and structs
constexpr size_t STATUS_RESPONSE_SIZE = 24;
static_assert(sizeof(StatusResponse) == STATUS_RESPONSE_SIZE);

/**
 * @brief Structure of the response for a setStatus request.
 */
struct SetStatusResponse {
  uint8_t message_start = 0xAA;
  uint8_t message_type = 0xFF;
  uint8_t unknown_2;
  uint8_t unknown_3;
  uint8_t checksum;
};

constexpr size_t SET_STATUS_RESPONSE_SIZE = 5;
static_assert(sizeof(SetStatusResponse) == SET_STATUS_RESPONSE_SIZE);

/**
 * @brief Expected structure of the packet received for Request::STATUS.
 */
struct TemperatureResponse {
  uint8_t message_start = 0xAA;
  uint8_t message_type = 0x0C;
  uint8_t remaining_length = 0x05;
  uint8_t zero_1 = 0x00;
  uint8_t temperature_1;  // in °C
  uint8_t temperature_2;  // in °C
  uint8_t temperature_3;  // in °C
  uint8_t zero_2 = 0x00;
  uint8_t checksum;
};

constexpr size_t TEMPERATURE_RESPONSE_SIZE = 9;
static_assert(sizeof(TemperatureResponse) == TEMPERATURE_RESPONSE_SIZE);

/**
 * @brief Structure of the request for selecting a specific speaker in the
 * speaker test mode.
 */
struct SetTestSpeakerRequest {
  uint8_t message_start = 0xAA;
  uint8_t message_type = 0x07;
  uint8_t remaining_length = 0x08;
  uint8_t one_1 = 0x01;
  uint8_t speaker;  // see TestSpeaker
  uint8_t zero_1 = 0x00;
  uint8_t zero_2 = 0x00;
  uint8_t zero_3 = 0x00;
  uint8_t zero_4 = 0x00;
  uint8_t nine_1 = 0x09;
  uint8_t two_b_1 = 0x2B;
  uint8_t checksum;
};

constexpr size_t SET_TEST_SPEAKER_REQUEST_SIZE = 12;
static_assert(sizeof(SetTestSpeakerRequest) == SET_TEST_SPEAKER_REQUEST_SIZE);

/**
 * @brief Structure of the request for the input gain.
 */
struct InputGainResponse {
  uint8_t message_start = 0xAA;
  uint8_t message_type = 0x08;
  uint8_t remaining_length = 0x03;
  uint8_t input_gain_byte_1;  // U24BE in unknown unit
  uint8_t input_gain_byte_2;
  uint8_t input_gain_byte_3;
  uint8_t checksum;
};

constexpr size_t INPUT_GAIN_RESPONSE_SIZE = 7;
static_assert(sizeof(InputGainResponse) == INPUT_GAIN_RESPONSE_SIZE);

/**
 * @brief Structure of the request for the idle time.
 */
struct IdleTimeResponse {
  uint8_t message_start = 0xAA;
  uint8_t message_type = 0x0F;
  uint8_t remaining_length = 0x03;
  uint8_t idle_time_byte_1;  // U24BE in seconds
  uint8_t idle_time_byte_2;
  uint8_t idle_time_byte_3;
  uint8_t checksum;
};

constexpr size_t IDLE_TIME_RESPONSE_SIZE = 7;
static_assert(sizeof(IdleTimeResponse) == IDLE_TIME_RESPONSE_SIZE);

}  // namespace z906lib
