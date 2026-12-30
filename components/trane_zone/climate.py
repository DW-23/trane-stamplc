from esphome import automation
import esphome.codegen as cg
from esphome.components import climate, text_sensor
import esphome.config_validation as cv
from esphome.const import UNIT_FAHRENHEIT

CODEOWNERS = []
DEPENDENCIES = []

trane_zone_ns = cg.esphome_ns.namespace("trane_zone")
TraneZoneClimate = trane_zone_ns.class_(
    "TraneZoneClimate", climate.Climate, cg.Component
)

CONF_ZONE = "zone"
CONF_MIN_SETPOINT = "min_setpoint"
CONF_MAX_SETPOINT = "max_setpoint"
CONF_DEADBAND = "deadband"
CONF_VERIFY_TIMEOUT = "verify_timeout"
CONF_MAX_RETRIES = "max_retries"
CONF_SUPPORTS_HEAT_COOL = "supports_heat_cool"
CONF_SUPPORTS_PRESETS = "supports_presets"
CONF_WRITE_STATUS = "write_status"
CONF_SET_MODE_ACTION = "set_mode_action"
CONF_SET_SETPOINTS_ACTION = "set_setpoints_action"

CONFIG_SCHEMA = climate.climate_schema(
    TraneZoneClimate, fixed_temperature_unit=UNIT_FAHRENHEIT
).extend(
    {
        cv.Required(CONF_ZONE): cv.int_range(min=1, max=6),
        cv.Optional(CONF_MIN_SETPOINT, default=55.0): cv.float_range(min=40, max=90),
        cv.Optional(CONF_MAX_SETPOINT, default=90.0): cv.float_range(min=50, max=99),
        cv.Optional(CONF_DEADBAND, default=3.0): cv.float_range(min=0, max=10),
        cv.Optional(
            CONF_VERIFY_TIMEOUT, default="20s"
        ): cv.positive_time_period_milliseconds,
        cv.Optional(CONF_MAX_RETRIES, default=2): cv.int_range(min=0, max=5),
        cv.Optional(CONF_SUPPORTS_HEAT_COOL, default=False): cv.boolean,
        cv.Optional(CONF_SUPPORTS_PRESETS, default=True): cv.boolean,
        cv.Optional(CONF_WRITE_STATUS): cv.use_id(text_sensor.TextSensor),
        # Variables available in the lambda: mode (climate::ClimateMode)
        cv.Required(CONF_SET_MODE_ACTION): automation.validate_automation(single=True),
        # Variables available in the lambda: hsp_f, csp_f (whole degrees F)
        cv.Required(CONF_SET_SETPOINTS_ACTION): automation.validate_automation(
            single=True
        ),
    }
).extend(cv.COMPONENT_SCHEMA)


async def to_code(config):
    var = await climate.new_climate(config)
    await cg.register_component(var, config)

    cg.add(var.set_zone(config[CONF_ZONE]))
    cg.add(var.set_setpoint_limits(config[CONF_MIN_SETPOINT], config[CONF_MAX_SETPOINT]))
    cg.add(var.set_deadband(config[CONF_DEADBAND]))
    cg.add(var.set_verify_timeout(config[CONF_VERIFY_TIMEOUT]))
    cg.add(var.set_max_retries(config[CONF_MAX_RETRIES]))
    cg.add(var.set_supports_heat_cool(config[CONF_SUPPORTS_HEAT_COOL]))
    cg.add(var.set_supports_presets(config[CONF_SUPPORTS_PRESETS]))
    if CONF_WRITE_STATUS in config:
        ts = await cg.get_variable(config[CONF_WRITE_STATUS])
        cg.add(var.set_write_status_sensor(ts))

    await automation.build_automation(
        var.get_set_mode_trigger(),
        [(climate.ClimateMode, "mode")],
        config[CONF_SET_MODE_ACTION],
    )
    await automation.build_automation(
        var.get_set_setpoints_trigger(),
        [(cg.float_, "hsp_f"), (cg.float_, "csp_f")],
        config[CONF_SET_SETPOINTS_ACTION],
    )
