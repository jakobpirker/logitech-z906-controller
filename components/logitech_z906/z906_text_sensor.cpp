#include "z906_text_sensor.h"

#include <cstdio>

#include "esphome/core/log.h"

namespace esphome {
namespace logitech_z906 {

static const char *const TAG = "logitech_z906.text_sensor";

// --- digital signal ------------------------------------------------------------

void Z906DigitalSignalTextSensor::setup() {
  this->parent_->add_on_state_callback([this]() { this->update_from_parent_(); });
  this->update_from_parent_();
}

void Z906DigitalSignalTextSensor::dump_config() { LOG_TEXT_SENSOR("", "Z906 Digital Signal", this); }

void Z906DigitalSignalTextSensor::update_from_parent_() {
  const auto snapshot = this->parent_->snapshot();
  if (!snapshot.valid)
    return;
  switch (static_cast<lib::AmplifierDigitalStatus>(snapshot.digital_signal)) {
    case lib::AmplifierDigitalStatus::NOT_APPLICABLE:
      this->publish_state("none");
      break;
    case lib::AmplifierDigitalStatus::DETECTED_51:
      this->publish_state("5.1");
      break;
    case lib::AmplifierDigitalStatus::DETECTED_20:
      this->publish_state("2.0");
      break;
    case lib::AmplifierDigitalStatus::UNKNOWN:
      this->publish_state("unknown");
      break;
    default: {
      char text[8];
      snprintf(text, sizeof(text), "0x%02X", snapshot.digital_signal);
      this->publish_state(text);
      break;
    }
  }
}

// --- firmware version --------------------------------------------------------------

void Z906VersionTextSensor::setup() {
  this->parent_->add_on_state_callback([this]() { this->update_from_parent_(); });
  this->update_from_parent_();
}

void Z906VersionTextSensor::dump_config() { LOG_TEXT_SENSOR("", "Z906 Firmware Version", this); }

void Z906VersionTextSensor::update_from_parent_() {
  const auto snapshot = this->parent_->snapshot();
  if (!snapshot.valid)
    return;
  char text[16];
  snprintf(text, sizeof(text), "%u.%u.%u", snapshot.version_major, snapshot.version_minor, snapshot.version_patch);
  this->publish_state(text);
}

}  // namespace logitech_z906
}  // namespace esphome
