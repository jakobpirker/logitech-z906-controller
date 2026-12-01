#pragma once

#include "esphome/components/text_sensor/text_sensor.h"
#include "esphome/core/component.h"

#include "logitech_z906.h"

namespace esphome {
namespace logitech_z906 {

/// Digital signal the amplifier detects: "5.1", "2.0", "none" or "unknown".
class Z906DigitalSignalTextSensor : public text_sensor::TextSensor, public Component {
 public:
  void set_parent(LogitechZ906Component *parent) { this->parent_ = parent; }
  void setup() override;
  void dump_config() override;

 protected:
  void update_from_parent_();
  LogitechZ906Component *parent_{nullptr};
};

/// Firmware version of the amplifier, e.g. "1.5.4".
class Z906VersionTextSensor : public text_sensor::TextSensor, public Component {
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
