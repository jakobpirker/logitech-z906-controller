#pragma once

#include "esphome/components/switch/switch.h"
#include "esphome/core/component.h"

#include "logitech_z906.h"

namespace esphome {
namespace logitech_z906 {

/// Power of the amplifier. Shows the real state: it turns on once the power-on
/// sequence has completed and the amplifier is out of standby.
class Z906PowerSwitch : public switch_::Switch, public Component {
 public:
  void set_parent(LogitechZ906Component *parent) { this->parent_ = parent; }
  void setup() override;
  void dump_config() override;

 protected:
  void write_state(bool state) override;
  void update_from_parent_();

  LogitechZ906Component *parent_{nullptr};
};

/// Mute of the amplifier.
class Z906MuteSwitch : public switch_::Switch, public Component {
 public:
  void set_parent(LogitechZ906Component *parent) { this->parent_ = parent; }
  void setup() override;
  void dump_config() override;

 protected:
  void write_state(bool state) override;
  void update_from_parent_();

  LogitechZ906Component *parent_{nullptr};
};

/// Turns the automatic effect on and off (see the auto_effect option): effect "none" while the
/// amplifier receives a 5.1 digital signal, 4.1 otherwise. The setting is remembered per input (the
/// switch follows the active input) and kept in the flash of the ESP by the hub.
class Z906AutoEffectSwitch : public switch_::Switch, public Component {
 public:
  void set_parent(LogitechZ906Component *parent) { this->parent_ = parent; }
  void setup() override;
  void dump_config() override;

 protected:
  void write_state(bool state) override;
  void update_from_parent_();

  LogitechZ906Component *parent_{nullptr};
};

}  // namespace logitech_z906
}  // namespace esphome
