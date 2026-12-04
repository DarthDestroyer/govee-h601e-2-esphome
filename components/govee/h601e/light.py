import esphome.codegen as cg
from esphome.components import light
import esphome.config_validation as cv
from esphome.const import (
    CONF_COLD_WHITE_COLOR_TEMPERATURE,
    CONF_ID,
    CONF_OUTPUT_ID,
    CONF_TYPE,
    CONF_WARM_WHITE_COLOR_TEMPERATURE,
)

from . import CONF_H601E_ID, GoveeH601E, govee_ns

DEPENDENCIES = ["h601e"]

MainLight = govee_ns.class_("GoveeH601EMainLight", light.LightOutput)
RingLight = govee_ns.class_("GoveeH601ERingLight", light.AddressableLight)

CONF_WHITE_1_IS_COLD = "white_1_is_cold"
CONF_KEEP_EFFECT = "keep_effect"

CONFIG_SCHEMA = cv.typed_schema(
    {
        "main": light.RGB_LIGHT_SCHEMA.extend(
            {
                cv.GenerateID(CONF_OUTPUT_ID): cv.declare_id(MainLight),
                cv.GenerateID(CONF_H601E_ID): cv.use_id(GoveeH601E),
                cv.Optional(
                    CONF_COLD_WHITE_COLOR_TEMPERATURE, default="6500K"
                ): cv.color_temperature,
                cv.Optional(
                    CONF_WARM_WHITE_COLOR_TEMPERATURE, default="2700K"
                ): cv.color_temperature,
                # H601E: Chip 0 (Weiß 1) = warm, Chip 1 (Weiß 2) = kalt
                cv.Optional(CONF_WHITE_1_IS_COLD, default=False): cv.boolean,
                cv.Optional(CONF_KEEP_EFFECT, default=True): cv.boolean,
            }
        ),
        "ring": light.ADDRESSABLE_LIGHT_SCHEMA.extend(
            {
                cv.GenerateID(CONF_OUTPUT_ID): cv.declare_id(RingLight),
                cv.GenerateID(CONF_H601E_ID): cv.use_id(GoveeH601E),
                cv.Optional(CONF_KEEP_EFFECT, default=True): cv.boolean,
            }
        ).extend(cv.COMPONENT_SCHEMA),
    },
    lower=True,
)


async def to_code(config):
    hub = await cg.get_variable(config[CONF_H601E_ID])
    var = cg.new_Pvariable(config[CONF_OUTPUT_ID], hub)
    await light.register_light(var, config)
    if config[CONF_KEEP_EFFECT]:
        state = await cg.get_variable(config[CONF_ID])
        cg.add(hub.keep_effect(state))
    if config[CONF_TYPE] == "main":
        cg.add(
            var.set_mireds(
                config[CONF_COLD_WHITE_COLOR_TEMPERATURE],
                config[CONF_WARM_WHITE_COLOR_TEMPERATURE],
            )
        )
        cg.add(var.set_white_1_is_cold(config[CONF_WHITE_1_IS_COLD]))
    else:
        await cg.register_component(var, config)
