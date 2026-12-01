import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import text_sensor
from esphome.const import ENTITY_CATEGORY_DIAGNOSTIC

from . import CONF_LOGITECH_Z906_ID, LogitechZ906Component, logitech_z906_ns

DEPENDENCIES = ["logitech_z906"]

CONF_DIGITAL_SIGNAL = "digital_signal"
CONF_FIRMWARE_VERSION = "firmware_version"

Z906DigitalSignalTextSensor = logitech_z906_ns.class_(
    "Z906DigitalSignalTextSensor", text_sensor.TextSensor, cg.Component
)
Z906VersionTextSensor = logitech_z906_ns.class_(
    "Z906VersionTextSensor", text_sensor.TextSensor, cg.Component
)

# Diagnostic entities: Home Assistant keeps them out of the automatically generated dashboards and
# lists them in the "Diagnostic" section of the device page.
CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_LOGITECH_Z906_ID): cv.use_id(LogitechZ906Component),
        cv.Optional(CONF_DIGITAL_SIGNAL): text_sensor.text_sensor_schema(
            Z906DigitalSignalTextSensor,
            icon="mdi:waveform",
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ).extend(cv.COMPONENT_SCHEMA),
        cv.Optional(CONF_FIRMWARE_VERSION): text_sensor.text_sensor_schema(
            Z906VersionTextSensor,
            icon="mdi:chip",
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ).extend(cv.COMPONENT_SCHEMA),
    }
)


async def to_code(config):
    parent = await cg.get_variable(config[CONF_LOGITECH_Z906_ID])
    for key in (CONF_DIGITAL_SIGNAL, CONF_FIRMWARE_VERSION):
        if conf := config.get(key):
            var = await text_sensor.new_text_sensor(conf)
            await cg.register_component(var, conf)
            cg.add(var.set_parent(parent))
