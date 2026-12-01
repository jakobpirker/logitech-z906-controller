"""ESPHome hub for the Logitech Z906 5.1 sound system (control port over UART)."""

import esphome.codegen as cg
from esphome import pins
import esphome.config_validation as cv
from esphome.components import uart
from esphome.const import CONF_ID

CODEOWNERS = []
DEPENDENCIES = ["uart"]

logitech_z906_ns = cg.esphome_ns.namespace("logitech_z906")
LogitechZ906Component = logitech_z906_ns.class_(
    "LogitechZ906Component", cg.PollingComponent, uart.UARTDevice
)

CONF_LOGITECH_Z906_ID = "logitech_z906_id"
CONF_POWER_PIN = "power_pin"
CONF_BOOT_DELAY = "boot_delay"
CONF_AUTO_EFFECT = "auto_effect"
CONF_READOUT_INTERVAL = "readout_interval"
CONF_PER_INPUT_SETTINGS = "per_input_settings"
CONF_RESTRICT_EFFECTS = "restrict_effects"
CONF_MAX_VOLUME_JUMP = "max_volume_jump"
CONF_SAVE_SETTINGS_ON_CHANGE = "save_settings_on_change"
CONF_REAPPLY_EFFECT_ON_POWER_ON = "reapply_effect_on_power_on"
CONF_REAPPLY_EFFECT_ON_INPUT_CHANGE = "reapply_effect_on_input_change"
CONF_DEFAULT_INPUT = "default_input"
CONF_DEFAULT_EFFECT = "default_effect"

# values match StatusActiveInput / StatusEffectType in the protocol header (checked by static_asserts in logitech_z906.cpp)
INPUTS = {"1": 0, "2": 1, "3": 2, "4": 3, "5": 4, "AUX": 5}
EFFECTS = {"3D": 0, "2.1": 1, "4.1": 2, "NONE": 3}

CONFIG_SCHEMA = (
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(LogitechZ906Component),
            cv.Required(CONF_POWER_PIN): pins.gpio_output_pin_schema,
            cv.Optional(
                CONF_BOOT_DELAY, default="800ms"
            ): cv.positive_time_period_milliseconds,
            cv.Optional(CONF_AUTO_EFFECT, default=False): cv.boolean,
            cv.Optional(CONF_PER_INPUT_SETTINGS, default=True): cv.boolean,
            cv.Optional(CONF_RESTRICT_EFFECTS, default=True): cv.boolean,
            cv.Optional(CONF_MAX_VOLUME_JUMP, default=0): cv.int_range(min=0, max=43),
            cv.Optional(
                CONF_READOUT_INTERVAL, default="60s"
            ): cv.positive_time_period_milliseconds,
            cv.Optional(CONF_SAVE_SETTINGS_ON_CHANGE, default=True): cv.boolean,
            cv.Optional(CONF_REAPPLY_EFFECT_ON_POWER_ON, default=True): cv.boolean,
            cv.Optional(CONF_REAPPLY_EFFECT_ON_INPUT_CHANGE, default=True): cv.boolean,
            cv.Optional(CONF_DEFAULT_INPUT): cv.one_of(*INPUTS, upper=True),
            cv.Optional(CONF_DEFAULT_EFFECT): cv.one_of(*EFFECTS, upper=True),
        }
    )
    .extend(cv.polling_component_schema("2s"))
    .extend(uart.UART_DEVICE_SCHEMA)
)

# 57600 baud, 8 data bits, odd parity, 1 stop bit (SERIAL_8O1 in the Arduino code)
FINAL_VALIDATE_SCHEMA = uart.final_validate_device_schema(
    "logitech_z906",
    baud_rate=57600,
    require_tx=True,
    require_rx=True,
    data_bits=8,
    parity="ODD",
    stop_bits=1,
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await uart.register_uart_device(var, config)

    power_pin = await cg.gpio_pin_expression(config[CONF_POWER_PIN])
    cg.add(var.set_power_pin(power_pin))
    cg.add(var.set_boot_delay(config[CONF_BOOT_DELAY]))
    cg.add(var.set_auto_effect(config[CONF_AUTO_EFFECT]))
    cg.add(var.set_per_input_settings(config[CONF_PER_INPUT_SETTINGS]))
    cg.add(var.set_restrict_effects(config[CONF_RESTRICT_EFFECTS]))
    cg.add(var.set_max_volume_jump(config[CONF_MAX_VOLUME_JUMP]))
    cg.add(var.set_readout_interval(config[CONF_READOUT_INTERVAL]))
    cg.add(var.set_save_settings_on_change(config[CONF_SAVE_SETTINGS_ON_CHANGE]))
    cg.add(var.set_reapply_effect_on_power_on(config[CONF_REAPPLY_EFFECT_ON_POWER_ON]))
    cg.add(var.set_reapply_effect_on_input_change(config[CONF_REAPPLY_EFFECT_ON_INPUT_CHANGE]))
    if CONF_DEFAULT_INPUT in config:
        cg.add(var.set_default_input(INPUTS[config[CONF_DEFAULT_INPUT]]))
    if CONF_DEFAULT_EFFECT in config:
        cg.add(var.set_default_effect(EFFECTS[config[CONF_DEFAULT_EFFECT]]))
