import esphome.codegen as cg
import esphome.config_validation as cv
import esphome.final_validate as fv
from esphome.components import button, cover, text_sensor
from esphome.const import CONF_CLOSE_DURATION, CONF_ID, CONF_OPEN_DURATION

from . import CONF_REMOTE_RECEIVER, DOMAIN, SomfyHub, somfy_ns

DEPENDENCIES = ["esp32"]

SomfyCover = somfy_ns.class_("SomfyCover", cover.Cover, cg.Component)

CONF_SOMFY_ID = "somfy_id"
CONF_REMOTE_CODE = "remote_code"
CONF_SOMFY_STORAGE_KEY = "storage_key"
CONF_SOMFY_STORAGE_NAMESPACE = "storage_namespace"
CONF_REPEAT_COMMAND_COUNT = "repeat_command_count"
CONF_PROG_BUTTON = "prog_button"
CONF_ROLLING_CODE_SENSOR = "rolling_code_sensor"
CONF_INITIAL_ROLLING_CODE = "initial_rolling_code"
CONF_ALLOWED_REMOTES = "allowed_remotes"
CONF_ENCRYPTION_KEY = "encryption_key"


def _storage_key_for(config):
    if CONF_SOMFY_STORAGE_KEY in config:
        return config[CONF_SOMFY_STORAGE_KEY]
    return f"rc_{config[CONF_REMOTE_CODE]:06x}"


def _storage_of(config):
    return (config[CONF_SOMFY_STORAGE_NAMESPACE], _storage_key_for(config))


CONFIG_SCHEMA = (
    cover.cover_schema(SomfyCover)
    .extend(
        {
            cv.GenerateID(CONF_SOMFY_ID): cv.use_id(SomfyHub),
            cv.Optional(CONF_PROG_BUTTON): cv.use_id(button.Button),
            cv.Optional(CONF_ROLLING_CODE_SENSOR): cv.use_id(text_sensor.TextSensor),
            cv.Required(CONF_OPEN_DURATION): cv.positive_time_period_milliseconds,
            cv.Required(CONF_CLOSE_DURATION): cv.positive_time_period_milliseconds,
            cv.Required(CONF_REMOTE_CODE): cv.hex_int_range(min=1, max=0xFFFFFF),
            cv.Optional(CONF_SOMFY_STORAGE_KEY): cv.All(cv.string, cv.Length(max=15)),
            cv.Optional(CONF_SOMFY_STORAGE_NAMESPACE, default="somfy"): cv.All(
                cv.string, cv.Length(max=15)
            ),
            cv.Optional(CONF_REPEAT_COMMAND_COUNT, default=4): cv.int_range(min=1, max=100),
            cv.Optional(CONF_INITIAL_ROLLING_CODE, default=1): cv.hex_int_range(
                min=1, max=0xFFFF
            ),
            cv.Optional(CONF_ENCRYPTION_KEY, default=0xA0): cv.hex_uint8_t,
            cv.Optional(CONF_ALLOWED_REMOTES, default=[]): cv.ensure_list(cv.hex_uint32_t),
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
)


def _final_validate(config):
    full_config = fv.full_config.get()
    hub_id = str(config[CONF_SOMFY_ID])

    if config[CONF_ALLOWED_REMOTES]:
        hubs = full_config.get(DOMAIN) or []
        if isinstance(hubs, dict):
            hubs = [hubs]
        hub = next((h for h in hubs if str(h[CONF_ID]) == hub_id), None)
        if hub is not None and CONF_REMOTE_RECEIVER not in hub:
            raise cv.Invalid(
                f"'{CONF_ALLOWED_REMOTES}' needs the somfy hub to have a "
                f"'{CONF_REMOTE_RECEIVER}' configured"
            )

    for other in full_config.get("cover") or []:
        if CONF_SOMFY_ID not in other or str(other[CONF_ID]) == str(config[CONF_ID]):
            continue
        if _storage_of(other) == _storage_of(config):
            namespace, key = _storage_of(config)
            raise cv.Invalid(
                "Somfy covers must not share storage_namespace/storage_key; "
                f"duplicate {namespace}/{key}"
            )
        # Two covers on one radio with the same remote address would fight over one
        # virtual remote even if their rolling-code storage differs.
        if (
            str(other[CONF_SOMFY_ID]) == hub_id
            and other[CONF_REMOTE_CODE] == config[CONF_REMOTE_CODE]
        ):
            raise cv.Invalid(
                f"Somfy covers on hub '{hub_id}' must not share "
                f"{CONF_REMOTE_CODE}: duplicate 0x{config[CONF_REMOTE_CODE]:06X}"
            )
    return config


FINAL_VALIDATE_SCHEMA = _final_validate


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await cover.register_cover(var, config)

    hub = await cg.get_variable(config[CONF_SOMFY_ID])
    cg.add(var.set_hub(hub))

    if CONF_PROG_BUTTON in config:
        btn = await cg.get_variable(config[CONF_PROG_BUTTON])
        cg.add(var.set_prog_button(btn))

    if CONF_ROLLING_CODE_SENSOR in config:
        sensor = await cg.get_variable(config[CONF_ROLLING_CODE_SENSOR])
        cg.add(var.set_rolling_code_sensor(sensor))

    cg.add(var.set_open_duration(config[CONF_OPEN_DURATION]))
    cg.add(var.set_close_duration(config[CONF_CLOSE_DURATION]))
    cg.add(var.set_remote_code(config[CONF_REMOTE_CODE]))
    cg.add(var.set_storage_key(_storage_key_for(config)))
    cg.add(var.set_storage_namespace(config[CONF_SOMFY_STORAGE_NAMESPACE]))
    cg.add(var.set_initial_rolling_code(config[CONF_INITIAL_ROLLING_CODE]))
    cg.add(var.set_repeat_count(config[CONF_REPEAT_COMMAND_COUNT]))
    cg.add(var.set_encryption_key(config[CONF_ENCRYPTION_KEY]))

    for code in config[CONF_ALLOWED_REMOTES]:
        cg.add(var.add_receive_remote_code(code))
