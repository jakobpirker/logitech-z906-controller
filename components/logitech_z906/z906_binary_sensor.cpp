#include "z906_binary_sensor.h"

#include "esphome/core/log.h"

namespace esphome {
namespace logitech_z906 {

static const char *const TAG = "logitech_z906.binary_sensor";

void Z906AutoStandbyBinarySensor::setup() {
  this->parent_->add_on_state_callback([this]() { this->update_from_parent_(); });
  this->update_from_parent_();
}

void Z906AutoStandbyBinarySensor::dump_config() { LOG_BINARY_SENSOR("", "Z906 Auto Standby", this); }

void Z906AutoStandbyBinarySensor::update_from_parent_() {
  const auto snapshot = this->parent_->snapshot();
  if (snapshot.valid)
    this->publish_state(snapshot.auto_standby == 0);  // the amplifier reports 0 = enabled
}

}  // namespace logitech_z906
}  // namespace esphome
