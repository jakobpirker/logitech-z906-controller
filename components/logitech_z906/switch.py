import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import switch
from esphome.const import ENTITY_CATEGORY_CONFIG

from . import CONF_LOGITECH_Z906_ID, LogitechZ906Component, logitech_z906_ns

DEPENDENCIES = ["logitech_z906"]

CONF_POWER = "power"
CONF_MUTE = "mute"
CONF_AUTO_EFFECT = "auto_effect"

Z906PowerSwitch = logitech_z906_ns.class_(
    "Z906PowerSwitch", switch.Switch, cg.Component
)
Z906MuteSwitch = logitech_z906_ns.class_("Z906MuteSwitch", switch.Switch, cg.Component)
Z906AutoEffectSwitch = logitech_z906_ns.class_(
    "Z906AutoEffectSwitch", switch.Switch, cg.Component
)


def _switch_schema(class_, icon):
    # nothing to restore: the real state comes from the amplifier
    return switch.switch_schema(
        class_, default_restore_mode="DISABLED", icon=icon
    ).extend(cv.COMPONENT_SCHEMA)


CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_LOGITECH_Z906_ID): cv.use_id(LogitechZ906Component),
        cv.Optional(CONF_POWER): _switch_schema(Z906PowerSwitch, "mdi:power"),
        cv.Optional(CONF_MUTE): _switch_schema(Z906MuteSwitch, "mdi:volume-mute"),
        # A setting, not a control: "config" keeps it out of the automatically generated dashboards
        # (device page, section "Configuration"). The state is the hub's (remembered per input and
        # kept in the flash), so the switch itself restores nothing.
        cv.Optional(CONF_AUTO_EFFECT): switch.switch_schema(
            Z906AutoEffectSwitch,
            default_restore_mode="DISABLED",
            icon="mdi:auto-fix",
            entity_category=ENTITY_CATEGORY_CONFIG,
        ).extend(cv.COMPONENT_SCHEMA),
    }
)


async def to_code(config):
    parent = await cg.get_variable(config[CONF_LOGITECH_Z906_ID])
    for key in (CONF_POWER, CONF_MUTE, CONF_AUTO_EFFECT):
        if conf := config.get(key):
            sw = await switch.new_switch(conf)
            await cg.register_component(sw, conf)
            cg.add(sw.set_parent(parent))
