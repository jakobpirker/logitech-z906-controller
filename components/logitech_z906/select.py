import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import select

from . import CONF_LOGITECH_Z906_ID, LogitechZ906Component, logitech_z906_ns

DEPENDENCIES = ["logitech_z906"]

CONF_INPUT = "input"
CONF_EFFECT = "effect"

# keep in sync with INPUT_OPTIONS / EFFECT_OPTIONS in logitech_z906_codec.hpp
INPUT_OPTIONS = ["1", "2", "3", "4", "5", "AUX"]
EFFECT_OPTIONS = ["3D", "4.1", "2.1", "None"]

Z906InputSelect = logitech_z906_ns.class_(
    "Z906InputSelect", select.Select, cg.Component
)
Z906EffectSelect = logitech_z906_ns.class_(
    "Z906EffectSelect", select.Select, cg.Component
)

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(CONF_LOGITECH_Z906_ID): cv.use_id(LogitechZ906Component),
        cv.Optional(CONF_INPUT): select.select_schema(Z906InputSelect).extend(
            cv.COMPONENT_SCHEMA
        ),
        cv.Optional(CONF_EFFECT): select.select_schema(Z906EffectSelect).extend(
            cv.COMPONENT_SCHEMA
        ),
    }
)


async def to_code(config):
    parent = await cg.get_variable(config[CONF_LOGITECH_Z906_ID])
    for key, options in ((CONF_INPUT, INPUT_OPTIONS), (CONF_EFFECT, EFFECT_OPTIONS)):
        if conf := config.get(key):
            sel = await select.new_select(conf, options=options)
            await cg.register_component(sel, conf)
            cg.add(sel.set_parent(parent))
