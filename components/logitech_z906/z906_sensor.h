#pragma once

#include "esphome/components/sensor/sensor.h"
#include "esphome/core/component.h"

#include "logitech_z906.h"

namespace esphome {
namespace logitech_z906 {

/// Base of the sensors that show one value of the amplifier: publishes whenever the hub reports a change.
class Z906SensorBase : public sensor::Sensor, public Component {
 public:
  void set_parent(LogitechZ906Component *parent) { this->parent_ = parent; }
  void setup() override;

 protected:
  /// Publishes the value if there is one.
  virtual void update_from(const lib::Controller::Snapshot &snapshot) = 0;

  LogitechZ906Component *parent_{nullptr};
};

/// One of the three temperatures of the amplifier, in °C.
class Z906TemperatureSensor : public Z906SensorBase {
 public:
  void set_index(uint8_t index) { this->index_ = index; }
  void dump_config() override;

 protected:
  void update_from(const lib::Controller::Snapshot &snapshot) override;
  uint8_t index_{0};
};

/// Time the amplifier has been idle, in seconds.
class Z906IdleTimeSensor : public Z906SensorBase {
 public:
  void dump_config() override;

 protected:
  void update_from(const lib::Controller::Snapshot &snapshot) override;
};

/// Input gain as the amplifier reports it (the unit is not known).
class Z906InputGainSensor : public Z906SensorBase {
 public:
  void dump_config() override;

 protected:
  void update_from(const lib::Controller::Snapshot &snapshot) override;
};

}  // namespace logitech_z906
}  // namespace esphome
