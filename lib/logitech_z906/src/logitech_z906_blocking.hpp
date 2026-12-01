#pragma once

// Blocking facade over the non-blocking core, with the method names and
// semantics of the original Arduino class. Framework independent, so it can be
// tested on the host. The Arduino adapter (logitech_z906.hpp) is a thin wrapper
// around it.

#include <cstdint>

#include "logitech_z906_core.hpp"

namespace z906lib {

class BlockingClient {
 public:
  explicit BlockingClient(Port &port, const Config &config = Config{}) : port_(port), ctl_(port, config) {}

  /// Drives the power pin low.
  void begin() { ctl_.begin(); }

  Controller &core() { return ctl_; }

  /// Gets the current status of the amplifier.
  bool getStatus(StatusResponse &status) {
    if (!run(ctl_.request(Request::STATUS)))
      return false;
    status = ctl_.status();
    return true;
  }

  /// Sets the status of the amplifier.
  bool setStatus(const StatusResponse &status) { return run(ctl_.write_status(status)); }

  /// Sends a command to the amplifier, true if it was acknowledged.
  bool sendCommand(Command command) { return run(ctl_.send_command(command)); }

  /// Gets the input gain, 0 on failure.
  uint32_t getInputGain() {
    InputGainResponse response;
    if (!run(ctl_.request(Request::INPUT_GAIN)) || !ctl_.last_response(response))
      return 0;
    return (static_cast<uint32_t>(response.input_gain_byte_1) << 16) |
           (static_cast<uint32_t>(response.input_gain_byte_2) << 8) | static_cast<uint32_t>(response.input_gain_byte_3);
  }

  /// Gets the idle time of the amplifier in seconds, 0 on failure.
  uint32_t getIdleTime() {
    IdleTimeResponse response;
    if (!run(ctl_.request(Request::IDLE_TIME)) || !ctl_.last_response(response))
      return 0;
    return (static_cast<uint32_t>(response.idle_time_byte_1) << 16) |
           (static_cast<uint32_t>(response.idle_time_byte_2) << 8) | static_cast<uint32_t>(response.idle_time_byte_3);
  }

  /// Gets the temperatures of the amplifier in °C.
  bool getTemperature(TemperatureResponse &temperature) {
    TemperatureResponse response;
    if (!run(ctl_.request(Request::TEMPERATURE)) || !ctl_.last_response(response))
      return false;
    temperature = response;
    return true;
  }

  bool startSpeakerTest(TestSpeaker speaker) { return run(ctl_.start_speaker_test(speaker)); }
  bool stopSpeakerTest() { return run(ctl_.stop_speaker_test()); }

  /// Turns the amplifier on or off. Always runs the whole sequence.
  bool setPowerState(bool state) {
    run(ctl_.set_power(state, true));
    return ctl_.powered() == state;
  }

  bool getPowerState() const { return ctl_.powered(); }

  /// Mutes or unmutes the amplifier, no traffic if the state does not change.
  bool setMuteState(bool state) {
    if (state == ctl_.muted())
      return true;
    return run(ctl_.send_command(state ? Command::SET_MUTE_ON : Command::SET_MUTE_OFF));
  }

  bool getMuteState() const { return ctl_.muted(); }

 private:
  /// Spins the core until the operation has finished.
  bool run(OpId id) {
    if (id == 0)
      return false;
    while (ctl_.op_state(id) == OpState::Pending) {
      ctl_.loop();
      port_.yield();
    }
    return ctl_.op_state(id) == OpState::Ok;
  }

  Port &port_;
  Controller ctl_;
};

}  // namespace z906lib
