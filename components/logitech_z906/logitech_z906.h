#pragma once

#include <functional>
#include <vector>

#include "esphome/components/uart/uart.h"
#include "esphome/core/component.h"
#include "esphome/core/gpio.h"
#include "esphome/core/preferences.h"

#include "logitech_z906_core.hpp"

namespace esphome {
namespace logitech_z906 {

namespace lib = ::z906lib;

/// ESPHome adapter of the Z906 core (lib/logitech_z906): UART for the serial
/// port, a GPIO for the power line, polling for the status. The protocol logic
/// lives in the core, see logitech_z906_core.hpp.
class LogitechZ906Component : public PollingComponent, public uart::UARTDevice {
 public:
  LogitechZ906Component();

  void setup() override;
  void loop() override;
  void update() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

  // --- configuration -------------------------------------------------------
  void set_power_pin(GPIOPin *pin) { this->power_pin_ = pin; }
  void set_boot_delay(uint32_t ms) { this->ctl_.config().boot_delay_ms = ms; }
  void set_auto_effect(bool enable) { this->ctl_.config().auto_effect = enable; }
  bool auto_effect() const { return this->ctl_.config().auto_effect; }
  /// Largest increase (in steps) of the master volume a single change from outside is accepted for,
  /// 0 = no limit, see Config::max_volume_jump.
  void set_max_volume_jump(uint8_t steps) { this->ctl_.config().max_volume_jump = steps; }
  /// Remember volume and auto effect per input (persisted in the flash of the ESP).
  void set_per_input_settings(bool enable) { this->ctl_.config().per_input_settings = enable; }
  /// Only accept the effects an input accepts, see allowed_effects() in the codec.
  void set_restrict_effects(bool enable) { this->ctl_.config().restrict_effects = enable; }
  /// The remembered settings of an input (also used by the tests).
  const lib::InputProfile &profile_for_test(uint8_t input) const { return this->ctl_.profile(input); }
  /// Auto effect is on for the active input.
  bool auto_effect_active() const { return this->ctl_.auto_effect_active(); }
  /// Turns the auto effect on or off for the active input, false if that was ignored (amplifier off).
  bool set_auto_effect_active_input(bool on) { return this->ctl_.set_auto_effect_active_input(on); }
  /// Temperatures, idle time and input gain are only read if an entity needs them.
  void enable_readouts() { this->readouts_enabled_ = true; }
  void set_readout_interval(uint32_t ms) { this->readout_interval_ms_ = ms; }
  void set_save_settings_on_change(bool enable) { this->ctl_.config().save_settings_on_change = enable; }
  void set_reapply_effect_on_power_on(bool enable) { this->ctl_.config().reapply_effect_on_power_on = enable; }
  void set_reapply_effect_on_input_change(bool enable) { this->ctl_.config().reapply_effect_on_input_change = enable; }
  /// `input` is a StatusActiveInput value (0 = input 1 ... 5 = AUX).
  void set_default_input(uint8_t input) { this->ctl_.config().power_on_input = input; }
  /// `effect` is a StatusEffectType value.
  void set_default_effect(uint8_t effect) { this->ctl_.config().power_on_effect = effect; }

  // --- state (updated from the periodic status poll) -----------------------
  /// True if the amplifier is switched on, responding and not in standby.
  bool is_on() const { return this->ctl_.is_on(); }
  bool has_status() const { return this->ctl_.has_status(); }
  bool is_muted() const { return this->ctl_.muted(); }
  /// Volume 0-43 as the amplifier counts it.
  uint8_t get_volume_raw() const { return this->ctl_.volume_raw(); }
  /// Master volume or the level of the rear, center or subwoofer channel, 0-43.
  uint8_t get_channel_volume(lib::Controller::VolumeChannel channel) const { return this->ctl_.channel_volume(channel); }
  /// All values the entities show, see lib::Controller::Snapshot.
  lib::Controller::Snapshot snapshot() const { return this->ctl_.snapshot(); }
  /// StatusActiveInput value (0-5), also an index into lib::INPUT_OPTIONS.
  uint8_t get_active_input() const { return this->ctl_.active_input(); }
  /// Effect of the currently active input.
  lib::StatusEffectType get_active_effect() const { return this->ctl_.active_effect(); }

  /// Called whenever one of the values above changed.
  void add_on_state_callback(std::function<void()> &&callback) { this->state_callbacks_.push_back(std::move(callback)); }

  // --- control (asynchronous) ----------------------------------------------
  void set_power(bool on) { this->ctl_.set_power(on); }
  void set_volume_raw(uint8_t volume) { this->ctl_.set_volume(volume); }  ///< 0 - 43
  /// 0 - 43. False if the change was not accepted (amplifier off, or a jump bigger than max_volume_jump).
  bool set_channel_volume(lib::Controller::VolumeChannel channel, uint8_t volume) {
    return this->ctl_.set_channel_volume(channel, volume) != 0;
  }
  void set_muted(bool muted) { this->ctl_.set_muted(muted); }
  void select_input(uint8_t input) { this->ctl_.select_input(static_cast<lib::StatusActiveInput>(input)); }
  /// False if the effect was refused (not accepted by the active input, or the amplifier is off).
  bool select_effect(lib::StatusEffectType effect) { return this->ctl_.select_effect(effect) != 0; }

 protected:
  /// Connects the core to the UART, the power pin and the ESPHome log.
  class UartPort : public lib::Port {
   public:
    explicit UartPort(LogitechZ906Component *parent) : parent_(parent) {}
    void write(const uint8_t *data, size_t len) override;
    bool read_byte(uint8_t &out) override;
    uint32_t now_ms() override;
    void set_power_pin(bool on) override;
    bool tracing() override;
    void trace(lib::TraceDir dir, const uint8_t *data, size_t len) override;
    void log(lib::LogLevel level, const char *message) override;

   protected:
    LogitechZ906Component *parent_;
  };

  static void on_state_changed_(void *context);
  static void on_profiles_changed_(void *context);

  GPIOPin *power_pin_{nullptr};
  bool readouts_enabled_{false};
  uint32_t readout_interval_ms_{60000};
  uint32_t last_readout_ms_{0};
  bool readout_due_{true};
  UartPort port_{this};
  lib::Controller ctl_{port_};  // declared after port_
  std::vector<std::function<void()>> state_callbacks_;
  ESPPreferenceObject profile_pref_;
};

}  // namespace logitech_z906
}  // namespace esphome
