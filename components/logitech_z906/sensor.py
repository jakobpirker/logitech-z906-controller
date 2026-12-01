import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import sensor
from esphome.const import (
    DEVICE_CLASS_DURATION,
    DEVICE_CLASS_TEMPERATURE,
    ENTITY_CATEGORY_DIAGNOSTIC,
    STATE_CLASS_MEASUREMENT,
    UNIT_CELSIUS,
    UNIT_SECOND,
)

from . import CONF_LOGITECH_Z906_ID, LogitechZ906Component, logitech_z906_ns

DEPENDENCIES = ["logitech_z906"]

CONF_TEMPERATURE_1 = "temperature_1"
CONF_TEMPERATURE_2 = "temperature_2"
CONF_TEMPERATURE_3 = "temperature_3"
CONF_IDLE_TIME = "idle_time"
CONF_INPUT_GAIN = "input_gain"

Z906TemperatureSensor = logitech_z906_ns.class_(
    "Z906TemperatureSensor", sensor.Sensor, cg.Component
)
Z906IdleTimeSensor = logitech_z906_ns.class_(
    "Z906IdleTimeSensor", sensor.Sensor, cg.Component
)
Z906InputGainSensor = logitech_z906_ns.class_(
    "Z906InputGainSensor", sensor.Sensor, cg.Component
)

TEMPERATURES = (CONF_TEMPERATURE_1, CONF_TEMPERATURE_2, CONF_TEMPERATURE_3)


def _temperature_schema():
    return sensor.sensor_schema(
        Z906TemperatureSensor,
        unit_of_measurement=UNIT_CELSIUS,
        accuracy_decimals=0,
        device_class=DEVICE_CLASS_TEMPERATURE,
        state_class=STATE_CLASS_MEASUREMENT,
        entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
    ).extend(cv.COMPONENT_SCHEMA)


# Diagnostic entities: Home Assistant keeps them out of the automatically generated dashboards and
# lists them in the "Diagnostic" section of the device page.
CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_LOGITECH_Z906_ID): cv.use_id(LogitechZ906Component),
        cv.Optional(CONF_TEMPERATURE_1): _temperature_schema(),
        cv.Optional(CONF_TEMPERATURE_2): _temperature_schema(),
        cv.Optional(CONF_TEMPERATURE_3): _temperature_schema(),
        cv.Optional(CONF_IDLE_TIME): sensor.sensor_schema(
            Z906IdleTimeSensor,
            unit_of_measurement=UNIT_SECOND,
            accuracy_decimals=0,
            device_class=DEVICE_CLASS_DURATION,
            state_class=STATE_CLASS_MEASUREMENT,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ).extend(cv.COMPONENT_SCHEMA),
        cv.Optional(CONF_INPUT_GAIN): sensor.sensor_schema(
            Z906InputGainSensor,
            accuracy_decimals=0,
            icon="mdi:gauge",
            state_class=STATE_CLASS_MEASUREMENT,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ).extend(cv.COMPONENT_SCHEMA),
    }
)


async def to_code(config):
    parent = await cg.get_variable(config[CONF_LOGITECH_Z906_ID])
    used = False
    for index, key in enumerate(TEMPERATURES):
        if conf := config.get(key):
            var = await sensor.new_sensor(conf)
            await cg.register_component(var, conf)
            cg.add(var.set_parent(parent))
            cg.add(var.set_index(index))
            used = True
    for key in (CONF_IDLE_TIME, CONF_INPUT_GAIN):
        if conf := config.get(key):
            var = await sensor.new_sensor(conf)
            await cg.register_component(var, conf)
            cg.add(var.set_parent(parent))
            used = True
    if used:
        # these values are not part of the status, the hub only asks for them if someone needs them
        cg.add(parent.enable_readouts())
