#pragma once

#include "esphome/components/number/number.h"
#include "esphome/core/component.h"

#include "logitech_z906.h"

namespace esphome {
namespace logitech_z906 {

/// Master volume or the level of the rear, center or subwoofer channel, in the steps of the
/// amplifier (0 to 43).
class Z906VolumeNumber : public number::Number, public Component {
 public:
  void set_parent(LogitechZ906Component *parent) { this->parent_ = parent; }
  /// A lib::Controller::VolumeChannel value, default is the master volume.
  void set_channel(uint8_t channel) { this->channel_ = static_cast<lib::Controller::VolumeChannel>(channel); }
  /// Shows and takes the master volume in percent (0 - 100) instead of in steps (100 % is step 43).
  void set_percent(bool percent) { this->percent_ = percent; }
  void setup() override;
  void dump_config() override;

 protected:
  void control(float value) override;
  void update_from_parent_();

  LogitechZ906Component *parent_{nullptr};
  lib::Controller::VolumeChannel channel_{lib::Controller::VolumeChannel::All};
  bool percent_{false};
};

}  // namespace logitech_z906
}  // namespace esphome
