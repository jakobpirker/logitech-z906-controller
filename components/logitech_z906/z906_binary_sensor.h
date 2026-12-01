#pragma once

#include "esphome/components/binary_sensor/binary_sensor.h"
#include "esphome/core/component.h"

#include "logitech_z906.h"

namespace esphome {
namespace logitech_z906 {

/// On while the automatic standby of the amplifier is enabled.
class Z906AutoStandbyBinarySensor : public binary_sensor::BinarySensor, public Component {
 public:
  void set_parent(LogitechZ906Component *parent) { this->parent_ = parent; }
  void setup() override;
  void dump_config() override;

 protected:
  void update_from_parent_();
  LogitechZ906Component *parent_{nullptr};
};

}  // namespace logitech_z906
}  // namespace esphome
