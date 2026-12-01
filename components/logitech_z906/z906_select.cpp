#include "z906_select.h"

#include "esphome/core/log.h"

namespace esphome {
namespace logitech_z906 {

static const char *const TAG = "logitech_z906.select";

// --- input -----------------------------------------------------------------

void Z906InputSelect::setup() {
  this->parent_->add_on_state_callback([this]() { this->update_from_parent_(); });
  this->update_from_parent_();
}

void Z906InputSelect::dump_config() { LOG_SELECT("", "Z906 Input", this); }

void Z906InputSelect::update_from_parent_() {
  if (this->parent_->has_status())
    this->publish_state(lib::INPUT_OPTIONS[this->parent_->get_active_input()]);
}

void Z906InputSelect::control(const std::string &value) {
  auto index = this->index_of(value);
  if (!index.has_value()) {
    ESP_LOGW(TAG, "Unknown input '%s'", value.c_str());
    return;
  }
  this->parent_->select_input(static_cast<uint8_t>(*index));
}

// --- effect ----------------------------------------------------------------

void Z906EffectSelect::setup() {
  this->parent_->add_on_state_callback([this]() { this->update_from_parent_(); });
  this->update_from_parent_();
}

void Z906EffectSelect::dump_config() { LOG_SELECT("", "Z906 Effect", this); }

void Z906EffectSelect::update_from_parent_() {
  if (this->parent_->has_status())
    this->publish_state(lib::EFFECT_OPTIONS[lib::effect_to_index(this->parent_->get_active_effect())]);
}

void Z906EffectSelect::control(const std::string &value) {
  auto index = this->index_of(value);
  if (!index.has_value()) {
    ESP_LOGW(TAG, "Unknown effect '%s'", value.c_str());
    return;
  }
  if (!this->parent_->select_effect(lib::effect_from_index(*index))) {
    // not accepted by the active input (or the amplifier is off): show what the amplifier really uses
    ESP_LOGW(TAG, "Effect '%s' is not accepted right now", value.c_str());
    this->update_from_parent_();
  }
}

}  // namespace logitech_z906
}  // namespace esphome
