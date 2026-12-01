#pragma once

// Arduino adapter: class LogitechZ906 with the public interface of the original
// blocking class, built on the framework independent core
// (logitech_z906_core.hpp). This is the only file of the library that depends on
// the Arduino core.
//
// All public methods are serialized with a mutex, so the object may be used from
// several tasks (e.g. a Ticker callback and Zigbee callbacks).
//
// Define LOGITECH_Z906_NO_GLOBAL_USING before including this file to keep the
// protocol type names (StatusResponse, Command, ...) out of the global namespace.

#include <Arduino.h>

#include <cstdio>
#include <functional>
#include <mutex>

#include "logitech_z906_blocking.hpp"

namespace z906lib {

/// Port for an Arduino HardwareSerial. The power line is switched through a callback.
class ArduinoPort : public Port {
 public:
  using PowerSwitchCallback = std::function<void(bool)>;

  ArduinoPort(HardwareSerial &serial, PowerSwitchCallback power_cb, bool print_serial_communication)
      : serial_(serial), power_cb_(std::move(power_cb)), print_(print_serial_communication) {}

  void write(const uint8_t *data, size_t len) override { serial_.write(data, len); }

  bool read_byte(uint8_t &out) override {
    if (serial_.available() > 0) {
      out = static_cast<uint8_t>(serial_.read());
      return true;
    }
    return false;
  }

  uint32_t now_ms() override { return static_cast<uint32_t>(millis()); }

  void set_power_pin(bool on) override {
    if (power_cb_)
      power_cb_(on);
  }

  bool tracing() override { return print_; }

  void trace(TraceDir dir, const uint8_t *data, size_t len) override {
    Serial.print(dir == TraceDir::Tx ? "Sending:   " : "Receiving: ");
    char hex[5];
    for (size_t i = 0; i < len; i++) {
      snprintf(hex, sizeof(hex), "0x%02X", data[i]);
      Serial.print(hex);
      Serial.print(", ");
    }
    Serial.println();
  }

  void yield() override { ::yield(); }

 private:
  HardwareSerial &serial_;
  PowerSwitchCallback power_cb_;
  bool print_;
};

}  // namespace z906lib

class LogitechZ906 {
 public:
  using PowerSwitchCallback = std::function<void(bool)>;

  LogitechZ906(
      HardwareSerial &serial, PowerSwitchCallback power_cb = [](bool) {}, bool print_serial_communication = false)
      : port_(serial, std::move(power_cb), print_serial_communication), client_(port_) {
    serial.begin(z906lib::BAUD_RATE, SERIAL_8O1);
    // TODO: wait for serial to be ready
    client_.begin();  // switches the power line off
  }

  LogitechZ906(const LogitechZ906 &) = delete;
  LogitechZ906 &operator=(const LogitechZ906 &) = delete;

  /// Gets the current status of the amplifier.
  bool getStatus(z906lib::StatusResponse &status) {
    std::lock_guard<std::mutex> lock(mutex_);
    return client_.getStatus(status);
  }

  /// Sets the status of the amplifier.
  bool setStatus(const z906lib::StatusResponse &status) {
    std::lock_guard<std::mutex> lock(mutex_);
    return client_.setStatus(status);
  }

  /// Sends a command to the amplifier.
  bool sendCommand(z906lib::Command command) {
    std::lock_guard<std::mutex> lock(mutex_);
    return client_.sendCommand(command);
  }

  /// Gets the input gain.
  uint32_t getInputGain() {
    std::lock_guard<std::mutex> lock(mutex_);
    return client_.getInputGain();
  }

  /// Gets the idle time of the amplifier.
  uint32_t getIdleTime() {
    std::lock_guard<std::mutex> lock(mutex_);
    return client_.getIdleTime();
  }

  /// Gets the temperature of the amplifier in °C.
  bool getTemperature(z906lib::TemperatureResponse &temperature) {
    std::lock_guard<std::mutex> lock(mutex_);
    return client_.getTemperature(temperature);
  }

  /// Starts a speaker test for the specified speaker.
  bool startSpeakerTest(z906lib::TestSpeaker speaker) {
    std::lock_guard<std::mutex> lock(mutex_);
    return client_.startSpeakerTest(speaker);
  }

  /// Stops the speaker test and resets the selected speaker.
  bool stopSpeakerTest() {
    std::lock_guard<std::mutex> lock(mutex_);
    return client_.stopSpeakerTest();
  }

  /// Turns the amplifier on or off.
  bool setPowerState(bool state) {
    std::lock_guard<std::mutex> lock(mutex_);
    return client_.setPowerState(state);
  }

  /// Returns true/false depending on whether the amplifier is powered on.
  bool getPowerState() {
    std::lock_guard<std::mutex> lock(mutex_);
    return client_.getPowerState();
  }

  /// Mutes or unmutes the amplifier.
  bool setMuteState(bool state) {
    std::lock_guard<std::mutex> lock(mutex_);
    return client_.setMuteState(state);
  }

  /// Returns true/false depending on whether the amplifier is muted.
  bool getMuteState() {
    std::lock_guard<std::mutex> lock(mutex_);
    return client_.getMuteState();
  }

 private:
  z906lib::ArduinoPort port_;
  z906lib::BlockingClient client_;
  std::mutex mutex_;
};

#ifndef LOGITECH_Z906_NO_GLOBAL_USING
// the example sketch uses these names unqualified
using z906lib::AmplifierDigitalStatus;
using z906lib::Command;
using z906lib::Request;
using z906lib::StatusActiveInput;
using z906lib::StatusEffectType;
using z906lib::StatusResponse;
using z906lib::TemperatureResponse;
using z906lib::TestSpeaker;
#endif
