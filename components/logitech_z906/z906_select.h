#pragma once

#include "esphome/components/select/select.h"
#include "esphome/core/component.h"

#include "logitech_z906.h"

namespace esphome {
namespace logitech_z906 {

/// Input selection (1-5, AUX).
class Z906InputSelect : public select::Select, public Component {
 public:
  void set_parent(LogitechZ906Component *parent) { this->parent_ = parent; }
  void setup() override;
  void dump_config() override;

 protected:
  void control(const std::string &value) override;
  void update_from_parent_();

  LogitechZ906Component *parent_{nullptr};
};

/// Sound effect (3D, 4.1, 2.1, None) of the currently active input.
class Z906EffectSelect : public select::Select, public Component {
 public:
  void set_parent(LogitechZ906Component *parent) { this->parent_ = parent; }
  void setup() override;
  void dump_config() override;

 protected:
  void control(const std::string &value) override;
  void update_from_parent_();

  LogitechZ906Component *parent_{nullptr};
};

}  // namespace logitech_z906
}  // namespace esphome
