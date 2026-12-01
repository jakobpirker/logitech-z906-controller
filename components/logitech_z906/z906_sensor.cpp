#include "z906_sensor.h"

#include "esphome/core/log.h"

namespace esphome {
namespace logitech_z906 {

static const char *const TAG = "logitech_z906.sensor";

void Z906SensorBase::setup() {
  this->parent_->add_on_state_callback([this]() { this->update_from(this->parent_->snapshot()); });
  this->update_from(this->parent_->snapshot());
}

void Z906TemperatureSensor::dump_config() { LOG_SENSOR("", "Z906 Temperature", this); }
void Z906TemperatureSensor::update_from(const lib::Controller::Snapshot &snapshot) {
  if (snapshot.has_temperature && this->index_ < 3)
    this->publish_state(snapshot.temperature[this->index_]);
}

void Z906IdleTimeSensor::dump_config() { LOG_SENSOR("", "Z906 Idle Time", this); }
void Z906IdleTimeSensor::update_from(const lib::Controller::Snapshot &snapshot) {
  if (snapshot.has_idle_time)
    this->publish_state(static_cast<float>(snapshot.idle_time));
}

void Z906InputGainSensor::dump_config() { LOG_SENSOR("", "Z906 Input Gain", this); }
void Z906InputGainSensor::update_from(const lib::Controller::Snapshot &snapshot) {
  if (snapshot.has_input_gain)
    this->publish_state(static_cast<float>(snapshot.input_gain));
}

}  // namespace logitech_z906
}  // namespace esphome
