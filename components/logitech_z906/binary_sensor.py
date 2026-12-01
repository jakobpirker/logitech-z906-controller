import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import binary_sensor
from esphome.const import ENTITY_CATEGORY_DIAGNOSTIC

from . import CONF_LOGITECH_Z906_ID, LogitechZ906Component, logitech_z906_ns

DEPENDENCIES = ["logitech_z906"]

CONF_AUTO_STANDBY = "auto_standby"

Z906AutoStandbyBinarySensor = logitech_z906_ns.class_(
    "Z906AutoStandbyBinarySensor", binary_sensor.BinarySensor, cg.Component
)

# Diagnostic entity: Home Assistant keeps it out of the automatically generated dashboards and
# lists it in the "Diagnostic" section of the device page.
CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_LOGITECH_Z906_ID): cv.use_id(LogitechZ906Component),
        cv.Optional(CONF_AUTO_STANDBY): binary_sensor.binary_sensor_schema(
            Z906AutoStandbyBinarySensor,
            icon="mdi:power-sleep",
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
        ).extend(cv.COMPONENT_SCHEMA),
    }
)


async def to_code(config):
    parent = await cg.get_variable(config[CONF_LOGITECH_Z906_ID])
    if conf := config.get(CONF_AUTO_STANDBY):
        var = await binary_sensor.new_binary_sensor(conf)
        await cg.register_component(var, conf)
        cg.add(var.set_parent(parent))
