#include "hub.h"

#include <cinttypes>
#include <cstdio>

#include "esphome/components/remote_base/somfy_rts_protocol.h"
#include "esphome/components/text_sensor/text_sensor.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"

namespace esphome {
namespace somfy {

static const char *const TAG = "somfy.hub";

namespace {
constexpr uint32_t RX_BURST_WINDOW_MS = 1500;
constexpr uint32_t TX_REPEAT_WAIT_US = 30000;
}  // namespace

void SomfyHub::dump_config() {
  ESP_LOGCONFIG(TAG, "Somfy RTS Hub:");
  ESP_LOGCONFIG(TAG, "  Transmitter: %s", this->remote_transmitter_ != nullptr ? "configured" : "MISSING");
  ESP_LOGCONFIG(TAG, "  RX callbacks: %u", static_cast<unsigned>(this->rx_callbacks_.size()));
}

void SomfyHub::send_command(uint32_t address, RtsCommand command, uint16_t rolling_code, uint8_t key,
                            uint8_t send_times) {
  if (this->remote_transmitter_ == nullptr) {
    ESP_LOGE(TAG, "No remote_transmitter configured");
    return;
  }

  auto call = this->remote_transmitter_->transmit();
  remote_base::SomfyRtsData data{};
  data.address = address;
  data.rolling_code = rolling_code;
  data.key = key;
  data.control = static_cast<uint8_t>(command);
  data.control_in_key = false;
  remote_base::SomfyRtsProtocol().encode(call.get_data(), data);
  call.set_send_times(send_times == 0 ? 1 : send_times);
  call.set_send_wait(TX_REPEAT_WAIT_US);
  call.perform();
}

bool SomfyHub::rx_is_duplicate_(const RtsDecodedFrame &frame) {
  const uint32_t now = millis();
  const bool duplicate = this->rx_last_valid_ && frame.remote_code == this->rx_last_frame_.remote_code &&
                         frame.rolling_code == this->rx_last_frame_.rolling_code &&
                         (now - this->rx_last_ms_) < RX_BURST_WINDOW_MS;
  this->rx_last_frame_ = frame;
  this->rx_last_valid_ = true;
  this->rx_last_ms_ = now;
  return duplicate;
}

bool SomfyHub::on_receive(remote_base::RemoteReceiveData data) {
  RtsDecodedFrame decoded;
  if (!decode_rts_frame(data.get_raw_data(), decoded))
    return false;

  if (this->rx_is_duplicate_(decoded))
    return true;

  ESP_LOGD(TAG, "RX remote=0x%06" PRIX32 " cmd=%s rolling=0x%04" PRIX16, decoded.remote_code,
           rts_command_name(decoded.command), decoded.rolling_code);

  if (this->detected_remote_sensor_ != nullptr) {
    char buf[40];
    snprintf(buf, sizeof(buf), "0x%06" PRIX32 " %s 0x%04" PRIX16, decoded.remote_code,
             rts_command_name(decoded.command), decoded.rolling_code);
    this->detected_remote_sensor_->publish_state(buf);
  }

  for (auto &cb : this->rx_callbacks_)
    cb(decoded);

  return true;
}

}  // namespace somfy
}  // namespace esphome
