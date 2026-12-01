#include "z906_number.h"

#include "esphome/core/log.h"

namespace esphome {
namespace logitech_z906 {

static const char *const TAG = "logitech_z906.number";

// number.py uses 0 - 43
static_assert(lib::MAX_VOLUME == 43, "update max_value in number.py");

void Z906VolumeNumber::setup() {
  this->parent_->add_on_state_callback([this]() { this->update_from_parent_(); });
  this->update_from_parent_();
}

void Z906VolumeNumber::dump_config() { LOG_NUMBER("", "Z906 Volume", this); }

void Z906VolumeNumber::update_from_parent_() {
  // while the amplifier is off the last known volume stays
  if (this->parent_->has_status())
    this->publish_state(this->percent_ ? lib::raw_to_percent(this->parent_->get_channel_volume(this->channel_))
                                       : this->parent_->get_channel_volume(this->channel_));
}

void Z906VolumeNumber::control(float value) {
  uint8_t raw;
  if (this->percent_)
    raw = lib::percent_to_raw(value);
  else if (!(value > 0.0f))
    raw = 0;
  else
    raw = value >= lib::MAX_VOLUME ? lib::MAX_VOLUME : static_cast<uint8_t>(value + 0.5f);
  // A change that was not accepted (amplifier off, or a jump bigger than max_volume_jump) must not stay
  // on the controller: publish the volume the amplifier really has, so the slider and everything that
  // follows this entity (like a media player that mirrors it) go back to it.
  if (!this->parent_->set_channel_volume(this->channel_, raw))
    this->update_from_parent_();
}

}  // namespace logitech_z906
}  // namespace esphome
