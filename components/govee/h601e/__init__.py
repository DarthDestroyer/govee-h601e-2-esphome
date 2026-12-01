"""Govee H601E (Recessed Downlight 2) – Hub für Hauptlicht und Außenring.

Beide Lichter teilen sich wie in der Original-Firmware einen SPI-Bus im Dual-Modus:
D0/MOSI = Hauptlicht (2x SM18635E), D1/MISO = Außenring (26x RGB).
"""

import esphome.codegen as cg
from esphome import pins
from esphome.components import text_sensor
from esphome.components.esp32 import include_builtin_idf_component
import esphome.config_validation as cv
from esphome.const import CONF_ID, ENTITY_CATEGORY_DIAGNOSTIC

CODEOWNERS = []
DEPENDENCIES = ["esp32"]
AUTO_LOAD = ["light", "text_sensor"]

CONF_H601E_ID = "h601e_id"
CONF_MAIN_PIN = "main_pin"
CONF_RING_PIN = "ring_pin"
CONF_POWER_PIN = "power_pin"
CONF_CURRENT = "current"
CONF_DIAGNOSTIC = "diagnostic"

govee_ns = cg.esphome_ns.namespace("govee_h601e")
GoveeH601E = govee_ns.class_("GoveeH601E", cg.Component)

# 6-Bit-Stromregister des SM18635E (Werte aus der Govee-Firmware)
CURRENT_SCHEMA = cv.Schema(
    {
        cv.Optional("red", default=18): cv.int_range(0, 63),
        cv.Optional("green", default=18): cv.int_range(0, 63),
        cv.Optional("blue", default=18): cv.int_range(0, 63),
        cv.Optional("white_1", default=25): cv.int_range(0, 63),
        cv.Optional("white_2", default=25): cv.int_range(0, 63),
    }
)

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(GoveeH601E),
        cv.Optional(CONF_MAIN_PIN, default=1): pins.internal_gpio_output_pin_number,
        cv.Optional(CONF_RING_PIN, default=10): pins.internal_gpio_output_pin_number,
        cv.Optional(CONF_POWER_PIN, default=5): pins.internal_gpio_output_pin_number,
        cv.Optional(CONF_CURRENT, default={}): CURRENT_SCHEMA,
        cv.Optional(CONF_DIAGNOSTIC): text_sensor.text_sensor_schema(
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC, icon="mdi:sine-wave"
        ),
    }
).extend(cv.COMPONENT_SCHEMA)


async def to_code(config):
    include_builtin_idf_component("esp_driver_spi")
    include_builtin_idf_component("esp_driver_gpio")

    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add(var.set_pins(config[CONF_MAIN_PIN], config[CONF_RING_PIN], config[CONF_POWER_PIN]))
    cur = config[CONF_CURRENT]
    cg.add(var.set_currents(cur["red"], cur["green"], cur["blue"], cur["white_1"], cur["white_2"]))
    if diag := config.get(CONF_DIAGNOSTIC):
        sens = await text_sensor.new_text_sensor(diag)
        cg.add(var.set_diag_sensor(sens))
