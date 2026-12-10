import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import (
    remote_base,
    remote_receiver,
    remote_transmitter,
    text_sensor,
)
from esphome.const import CONF_ID

DEPENDENCIES = ["esp32"]
AUTO_LOAD = ["button", "text_sensor"]
MULTI_CONF = True

DOMAIN = "somfy"

somfy_ns = cg.esphome_ns.namespace("somfy")
SomfyHub = somfy_ns.class_("SomfyHub", cg.Component)

CONF_REMOTE_TRANSMITTER = "remote_transmitter"
CONF_REMOTE_RECEIVER = "remote_receiver"
CONF_DETECTED_REMOTE = "detected_remote"


def _validate(config):
    if CONF_DETECTED_REMOTE in config and CONF_REMOTE_RECEIVER not in config:
        raise cv.Invalid(
            f"'{CONF_DETECTED_REMOTE}' needs a '{CONF_REMOTE_RECEIVER}' configured"
        )
    return config


CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(SomfyHub),
            cv.Required(CONF_REMOTE_TRANSMITTER): cv.use_id(
                remote_transmitter.RemoteTransmitterComponent
            ),
            cv.Optional(CONF_REMOTE_RECEIVER): cv.use_id(
                remote_receiver.RemoteReceiverComponent
            ),
            cv.Optional(CONF_DETECTED_REMOTE): cv.use_id(text_sensor.TextSensor),
        }
    ).extend(cv.COMPONENT_SCHEMA),
    _validate,
)


async def to_code(config):
    # Ensure native Somfy RTS encoder is linked (TX-only protocol in remote_base).
    remote_base.request_protocol("somfy_rts")

    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)

    tx = await cg.get_variable(config[CONF_REMOTE_TRANSMITTER])
    cg.add(var.set_remote_transmitter(tx))

    if CONF_REMOTE_RECEIVER in config:
        rx = await cg.get_variable(config[CONF_REMOTE_RECEIVER])
        # ESPHome 2026.10+: listener slots are sized at codegen time.
        remote_base.add_listener(rx, var)

    if CONF_DETECTED_REMOTE in config:
        sensor = await cg.get_variable(config[CONF_DETECTED_REMOTE])
        cg.add(var.set_detected_remote_sensor(sensor))
