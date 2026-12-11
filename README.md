# esphome-somfy

An ESPHome external component for controlling Somfy RTS blinds and shades on ESP32.

## Features

- **TX**: Uses ESPHome's built-in `remote_base` Somfy RTS encoder with NVS-backed rolling code persistence.
- **RX**: Decodes Somfy RTS frames via `remote_receiver` to keep cover state in sync when physical remotes are used, and optionally publishes detected remote addresses to a `text_sensor`.
- **Cover**: Time-based position tracking with open, close, stop, and program support.

## Requirements

- ESP32 (ESP-IDF framework)
- ESPHome 2026.10+
- A 433.42 MHz transmitter (and optional receiver), e.g. CC1101

## Configuration

### Basic hardware configuration

Set up any ESP32 with a 433.42 MHz radio by defining the transmitter, optional receiver, hub, and covers yourself:

```yaml
external_components:
  - source: github://solidifiedco/esphome-somfy

remote_transmitter:
  id: rts_tx
  pin: GPIOXX
  carrier_duty_percent: 100%

remote_receiver:
  id: rts_rx
  pin: GPIOXX
  tolerance: 50%
  filter: 250us
  idle: 10ms

somfy:
  remote_transmitter: rts_tx
  remote_receiver: rts_rx          # optional
  detected_remote: last_remote     # optional, requires remote_receiver

button:
  - platform: template
    id: shade_prog
    name: "Program Shade"

text_sensor:
  - platform: template
    id: last_remote
    name: "Last Detected Remote"
  - platform: template
    id: shade_rolling_code
    name: "Shade Rolling Code"
    entity_category: diagnostic

cover:
  - platform: somfy
    name: "Shade"
    remote_code: 0x123456
    open_duration: 20s
    close_duration: 20s
    prog_button: shade_prog              # optional
    rolling_code_sensor: shade_rolling_code  # optional
    allowed_remotes: [0x654321]          # optional, requires remote_receiver
```

#### Solidified board (not yet available)

Solidified hardware is **not yet available**. Once it ships, include the board package instead of configuring the radio yourself:

```yaml
packages:
  board: github://solidifiedco/esphome-somfy/packages/solidified.yaml@main

external_components:
  - source: github://solidifiedco/esphome-somfy

button:
  - platform: template
    id: shade_prog
    name: "Program Shade"

text_sensor:
  - platform: template
    id: shade_rolling_code
    name: "Shade Rolling Code"
    entity_category: diagnostic

cover:
  - platform: somfy
    name: "Shade"
    remote_code: 0x123456
    open_duration: 20s
    close_duration: 20s
    prog_button: shade_prog              # optional
    rolling_code_sensor: shade_rolling_code  # optional
    allowed_remotes: [0x654321]          # optional
```

Your device YAML only needs the covers and buttons. The board package ([`packages/solidified.yaml`](packages/solidified.yaml)) already sets up:

- ESP32-C3 target, SPI bus, and CC1101 at 433.42 MHz
- Transmitter and receiver pins with automatic TX/RX switching
- `somfy` hub (`somfy_hub`)
- `last_remote` diagnostic text sensor (disabled by default in Home Assistant)

### Hub Options

The `somfy` hub owns the radio. Most setups have one; multiple hubs are allowed (for example, two radios), and each cover then needs `somfy_id` to pick one.

| Option | Required | Description |
| --- | --- | --- |
| `id` | No | Hub ID, referenced by a cover's `somfy_id`. |
| `remote_transmitter` | Yes | ID of the `remote_transmitter` used to send commands. |
| `remote_receiver` | No | ID of the `remote_receiver`. Required for `detected_remote` and for a cover's `allowed_remotes`. |
| `detected_remote` | No | Template `text_sensor` ID that publishes `<address> <command> <rolling_code>` for every frame heard, from any remote. Useful for finding a physical remote's address. |

### Pairing a Shade

Each cover acts as its own virtual remote with a unique `remote_code`. To pair it with a motor, put the motor in programming mode with an existing remote (hold its PROG button), then press the cover's `prog_button`.

### Rolling Code Storage

Somfy RTS requires every command to carry a rolling code that the motor remembers. Each cover keeps its counter in the ESP32's NVS flash under `storage_namespace` / `storage_key` (default key `rc_<remote_code>`):

- The counter is saved **before** each transmission, so a code is never sent twice, even after a power loss.
- The first code sent is `initial_rolling_code` (default `1`). After that the stored counter is used.
- Normal reflashing and OTA updates keep the counter. Erasing the device's flash resets it to `initial_rolling_code`, and the motor will then ignore commands until the cover is paired again.
- To back up a cover, add a `rolling_code_sensor`. If you replace the device, keep the same `remote_code` and set `initial_rolling_code` to the last value the sensor showed; the motor then accepts it without re-pairing.
- Changing `remote_code`, `storage_namespace` or `storage_key` starts a new counter, so re-pair the cover afterward. Covers must not share a `storage_namespace` / `storage_key` pair, and two covers on the same hub must not share a `remote_code`; both are rejected at config time.

### Cover Options

| Option | Required | Default | Description |
| --- | --- | --- | --- |
| `remote_code` | Yes | — | 24-bit virtual remote address (`0x000001`–`0xFFFFFF`). |
| `open_duration` | Yes | — | Time to travel from closed to open. |
| `close_duration` | Yes | — | Time to travel from open to closed. |
| `somfy_id` | No | auto | ID of the `somfy` hub (only needed if multiple hubs are defined). |
| `prog_button` | No | — | Template `button` ID that sends the Somfy `PROG` command when pressed. |
| `rolling_code_sensor` | No | — | Template `text_sensor` ID that publishes the next rolling code stored in NVS (updated on boot and after each command). |
| `initial_rolling_code` | No | `1` | Starting rolling code if none is stored in NVS (`1`–`65535`). |
| `storage_namespace` | No | `somfy` | NVS namespace for rolling code persistence (max 15 chars). |
| `storage_key` | No | `rc_<remote_code>` | NVS key for rolling code persistence (max 15 chars). |
| `repeat_command_count` | No | `4` | Number of frame repetitions per transmission (`1`–`100`). |
| `encryption_key` | No | `0xA0` | Somfy RTS encryption key byte. |
| `allowed_remotes` | No | `[]` | List of physical remote addresses whose Up, Down and My presses sync this cover's state. |
## Development

`make test` builds and runs the host-side decoder tests in `tests/` (needs only a C++17 compiler).
