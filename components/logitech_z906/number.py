import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import number
from esphome.const import CONF_MODE, ENTITY_CATEGORY_CONFIG

from . import CONF_LOGITECH_Z906_ID, LogitechZ906Component, logitech_z906_ns

DEPENDENCIES = ["logitech_z906"]

CONF_VOLUME = "volume"
CONF_VOLUME_PERCENT = "volume_percent"
CONF_REAR_VOLUME = "rear_volume"
CONF_CENTER_VOLUME = "center_volume"
CONF_SUBWOOFER_VOLUME = "subwoofer_volume"

# the amplifier counts the volume from 0 to 43 (MAX_VOLUME in the protocol header,
# checked by a static_assert in z906_number.cpp)
MAX_VOLUME = 43

# values of lib::Controller::VolumeChannel
CHANNELS = {
    CONF_VOLUME: 0,
    CONF_REAR_VOLUME: 1,
    CONF_CENTER_VOLUME: 2,
    CONF_SUBWOOFER_VOLUME: 3,
}

Z906VolumeNumber = logitech_z906_ns.class_(
    "Z906VolumeNumber", number.Number, cg.Component
)


def _number_schema(**kwargs):
    return (
        number.number_schema(Z906VolumeNumber, **kwargs)
        .extend(
            {
                cv.Optional(CONF_MODE, default="SLIDER"): cv.enum(
                    number.NUMBER_MODES, upper=True
                )
            }
        )
        .extend(cv.COMPONENT_SCHEMA)
    )


# The channel levels are settings, not controls: with the "config" entity category Home Assistant
# keeps them out of the automatically generated dashboards and lists them in the
# "Configuration" section of the device page.
CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_LOGITECH_Z906_ID): cv.use_id(LogitechZ906Component),
        cv.Optional(CONF_VOLUME): _number_schema(icon="mdi:volume-high"),
        # Master volume in percent (0 - 100, 100 % is step 43), for external
        # controllers that need a percentage. A setting like the channel levels: category "config".
        cv.Optional(CONF_VOLUME_PERCENT): _number_schema(
            icon="mdi:volume-high",
            entity_category=ENTITY_CATEGORY_CONFIG,
            unit_of_measurement="%",
        ),
        cv.Optional(CONF_REAR_VOLUME): _number_schema(
            icon="mdi:speaker", entity_category=ENTITY_CATEGORY_CONFIG
        ),
        cv.Optional(CONF_CENTER_VOLUME): _number_schema(
            icon="mdi:speaker", entity_category=ENTITY_CATEGORY_CONFIG
        ),
        cv.Optional(CONF_SUBWOOFER_VOLUME): _number_schema(
            icon="mdi:speaker-wireless", entity_category=ENTITY_CATEGORY_CONFIG
        ),
    }
)


async def to_code(config):
    parent = await cg.get_variable(config[CONF_LOGITECH_Z906_ID])
    for key, channel in CHANNELS.items():
        if conf := config.get(key):
            var = await number.new_number(
                conf, min_value=0, max_value=MAX_VOLUME, step=1
            )
            await cg.register_component(var, conf)
            cg.add(var.set_parent(parent))
            cg.add(var.set_channel(channel))
    if conf := config.get(CONF_VOLUME_PERCENT):
        var = await number.new_number(conf, min_value=0, max_value=100, step=1)
        await cg.register_component(var, conf)
        cg.add(var.set_parent(parent))
        cg.add(var.set_channel(0))
        cg.add(var.set_percent(True))
