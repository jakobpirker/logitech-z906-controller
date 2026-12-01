#include "z906_switch.h"

#include "esphome/core/log.h"

namespace esphome {
namespace logitech_z906 {

static const char *const TAG = "logitech_z906.switch";

// --- power -----------------------------------------------------------------

void Z906PowerSwitch::setup() {
  this->parent_->add_on_state_callback([this]() { this->update_from_parent_(); });
  this->update_from_parent_();
}

void Z906PowerSwitch::dump_config() { LOG_SWITCH("", "Z906 Power", this); }

void Z906PowerSwitch::update_from_parent_() { this->publish_state(this->parent_->is_on()); }

// The state is published when the amplifier has really changed, not here.
void Z906PowerSwitch::write_state(bool state) { this->parent_->set_power(state); }

// --- mute ------------------------------------------------------------------

void Z906MuteSwitch::setup() {
  this->parent_->add_on_state_callback([this]() { this->update_from_parent_(); });
  this->update_from_parent_();
}

void Z906MuteSwitch::dump_config() { LOG_SWITCH("", "Z906 Mute", this); }

void Z906MuteSwitch::update_from_parent_() { this->publish_state(this->parent_->is_muted()); }

void Z906MuteSwitch::write_state(bool state) { this->parent_->set_muted(state); }

// --- automatic effect --------------------------------------------------------

void Z906AutoEffectSwitch::setup() {
  // the state is the hub's (per input, restored by the hub), nothing to restore here
  this->parent_->add_on_state_callback([this]() { this->update_from_parent_(); });
  this->update_from_parent_();
}

void Z906AutoEffectSwitch::dump_config() { LOG_SWITCH("", "Z906 Auto Effect", this); }

void Z906AutoEffectSwitch::update_from_parent_() { this->publish_state(this->parent_->auto_effect_active()); }

// A setting of the active input; ignored while the amplifier is off, the switch then shows the old state.
void Z906AutoEffectSwitch::write_state(bool state) {
  this->parent_->set_auto_effect_active_input(state);
  this->update_from_parent_();
}

}  // namespace logitech_z906
}  // namespace esphome
