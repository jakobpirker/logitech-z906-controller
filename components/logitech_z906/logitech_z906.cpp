#include "logitech_z906.h"

#include <cinttypes>

#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"
#include "esphome/core/log.h"

namespace esphome {
namespace logitech_z906 {

static const char *const TAG = "logitech_z906";

namespace {
// What is kept in the flash: the settings of the inputs. Bump the version if the layout changes.
constexpr uint32_t PROFILE_STORE_VERSION = 1;
struct StoredProfiles {
  uint32_t version;
  lib::InputProfile profiles[lib::NUM_INPUTS];
};
}  // namespace

// The YAML schema (__init__.py, select.py) maps option names to these values.
static_assert(static_cast<uint8_t>(lib::StatusActiveInput::INPUT_1) == 0 &&
                  static_cast<uint8_t>(lib::StatusActiveInput::INPUT_2) == 1 &&
                  static_cast<uint8_t>(lib::StatusActiveInput::INPUT_3) == 2 &&
                  static_cast<uint8_t>(lib::StatusActiveInput::INPUT_4) == 3 &&
                  static_cast<uint8_t>(lib::StatusActiveInput::INPUT_5) == 4 &&
                  static_cast<uint8_t>(lib::StatusActiveInput::INPUT_AUX) == 5,
              "INPUTS in __init__.py and the input select options in select.py are out of sync");
static_assert(static_cast<uint8_t>(lib::StatusEffectType::EFFECT_3D) == 0 &&
                  static_cast<uint8_t>(lib::StatusEffectType::EFFECT_2_1) == 1 &&
                  static_cast<uint8_t>(lib::StatusEffectType::EFFECT_4_1) == 2 &&
                  static_cast<uint8_t>(lib::StatusEffectType::EFFECT_NONE) == 3,
              "EFFECTS in __init__.py is out of sync");
static_assert(lib::NUM_INPUTS == 6 && lib::NUM_EFFECTS == 4, "option lists in select.py are out of sync");

// ---------------------------------------------------------------------------
// port
// ---------------------------------------------------------------------------

void LogitechZ906Component::UartPort::write(const uint8_t *data, size_t len) {
  this->parent_->write_array(data, len);
}

bool LogitechZ906Component::UartPort::read_byte(uint8_t &out) {
  // UARTDevice::read_byte() waits for data and logs an error if there is none, so it
  // must only be called when a byte is available (the core polls this port).
  if (this->parent_->available() == 0)
    return false;
  return this->parent_->UARTDevice::read_byte(&out);
}

uint32_t LogitechZ906Component::UartPort::now_ms() { return millis(); }

void LogitechZ906Component::UartPort::set_power_pin(bool on) {
  if (this->parent_->power_pin_ != nullptr)
    this->parent_->power_pin_->digital_write(on);
}

bool LogitechZ906Component::UartPort::tracing() { return ESPHOME_LOG_LEVEL >= ESPHOME_LOG_LEVEL_VERBOSE; }

void LogitechZ906Component::UartPort::trace(lib::TraceDir dir, const uint8_t *data, size_t len) {
  char text[3 * 48 + 1];
  size_t used = 0;
  for (size_t i = 0; i < len && used + 4 <= sizeof(text); i++)
    used += snprintf(text + used, sizeof(text) - used, "%02X ", data[i]);
  text[used] = '\0';
  ESP_LOGV(TAG, "%s %s", dir == lib::TraceDir::Tx ? "TX:" : "RX:", text);
}

void LogitechZ906Component::UartPort::log(lib::LogLevel level, const char *message) {
  switch (level) {
    case lib::LogLevel::Error:
      ESP_LOGE(TAG, "%s", message);
      break;
    case lib::LogLevel::Warn:
      ESP_LOGW(TAG, "%s", message);
      break;
    default:
      ESP_LOGD(TAG, "%s", message);
      break;
  }
}

// ---------------------------------------------------------------------------
// component
// ---------------------------------------------------------------------------

LogitechZ906Component::LogitechZ906Component() {
  lib::Config &config = this->ctl_.config();
  config.command_attempts = 2;
  config.boot_delay_ms = 800;
  config.refresh_after_power_on = true;
  config.save_settings_on_change = true;
  config.reapply_effect_on_power_on = true;
  config.reapply_effect_on_input_change = true;
  config.per_input_settings = true;
  config.restrict_effects = true;
}

void LogitechZ906Component::setup() {
  if (this->power_pin_ != nullptr)
    this->power_pin_->setup();
  if (this->ctl_.config().per_input_settings) {
    this->profile_pref_ = global_preferences->make_preference<StoredProfiles>(
        fnv1_hash("logitech_z906.input_profiles"), true);
    StoredProfiles stored{};
    if (this->profile_pref_.load(&stored) && stored.version == PROFILE_STORE_VERSION)
      this->ctl_.set_profiles(stored.profiles);
    this->ctl_.set_profile_callback(&LogitechZ906Component::on_profiles_changed_, this);
  }
  this->ctl_.set_state_callback(&LogitechZ906Component::on_state_changed_, this);
  this->ctl_.begin();  // switches the power line off
}

void LogitechZ906Component::loop() { this->ctl_.loop(); }

void LogitechZ906Component::update() {
  // The slowly changing values (temperatures, idle time, input gain) are read right after power-on
  // and then every readout_interval. This has to come first: poll() makes the core busy, and
  // poll_readouts() only acts on an idle core. The status poll of this tick is skipped then.
  if (this->readouts_enabled_) {
    if (!this->ctl_.powered()) {
      this->readout_due_ = true;
    } else {
      const uint32_t now = millis();
      if (this->readout_due_ || now - this->last_readout_ms_ >= this->readout_interval_ms_) {
        if (this->ctl_.poll_readouts() != 0) {  // 0: the core was busy, try again with the next update
          this->readout_due_ = false;
          this->last_readout_ms_ = now;
          return;
        }
      }
    }
  }
  this->ctl_.poll();
}

void LogitechZ906Component::on_profiles_changed_(void *context) {
  auto *self = static_cast<LogitechZ906Component *>(context);
  StoredProfiles stored{};
  stored.version = PROFILE_STORE_VERSION;
  for (uint8_t i = 0; i < lib::NUM_INPUTS; i++)
    stored.profiles[i] = self->ctl_.profile(i);
  self->profile_pref_.save(&stored);  // ESPHome batches the flash writes
}

void LogitechZ906Component::on_state_changed_(void *context) {
  auto *self = static_cast<LogitechZ906Component *>(context);
  for (auto &callback : self->state_callbacks_)
    callback();
}

void LogitechZ906Component::dump_config() {
  const lib::Config &config = this->ctl_.config();
  ESP_LOGCONFIG(TAG, "Logitech Z906:");
  LOG_PIN("  Power Pin: ", this->power_pin_);
  ESP_LOGCONFIG(TAG,
                "  Boot delay: %" PRIu32 " ms\n"
                "  Auto effect: %s\n"
                "  Save settings on change: %s\n"
                "  Re-apply effect on power-on: %s\n"
                "  Re-apply effect on input change: %s\n"
                "  Settings per input: %s\n"
                "  Restrict effects per input: %s",
                config.boot_delay_ms, YESNO(config.auto_effect), YESNO(config.save_settings_on_change),
                YESNO(config.reapply_effect_on_power_on), YESNO(config.reapply_effect_on_input_change),
                YESNO(config.per_input_settings), YESNO(config.restrict_effects));
  if (config.power_on_input >= 0)
    ESP_LOGCONFIG(TAG, "  Default input: %s", lib::INPUT_OPTIONS[config.power_on_input % lib::NUM_INPUTS]);
  if (config.power_on_effect >= 0)
    ESP_LOGCONFIG(TAG, "  Default effect: %s",
                  lib::EFFECT_OPTIONS[lib::effect_to_index(static_cast<lib::StatusEffectType>(config.power_on_effect))]);
  if (this->readouts_enabled_)
    ESP_LOGCONFIG(TAG, "  Readout interval: %" PRIu32 " ms", this->readout_interval_ms_);
  LOG_UPDATE_INTERVAL(this);
}

}  // namespace logitech_z906
}  // namespace esphome
