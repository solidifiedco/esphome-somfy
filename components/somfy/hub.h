#pragma once

#include <cstdint>
#include <functional>
#include <vector>

#include "esphome/components/remote_base/remote_base.h"
#include "esphome/components/remote_transmitter/remote_transmitter.h"
#include "esphome/core/component.h"
#include "rts_decoder.h"

namespace esphome {
namespace text_sensor {
class TextSensor;
}
}  // namespace esphome

namespace esphome {
namespace somfy {

using RtsRxCallback = std::function<void(const RtsDecodedFrame &frame)>;

/// Radio hub: native SomfyRtsProtocol for TX, custom decoder for RX.
class SomfyHub : public Component, public remote_base::RemoteReceiverListener {
 public:
  void dump_config() override;

  void set_remote_transmitter(remote_transmitter::RemoteTransmitterComponent *t) { this->remote_transmitter_ = t; }
  /// Publishes `<address> <command> <rolling_code>` for every frame heard, from any remote.
  void set_detected_remote_sensor(text_sensor::TextSensor *ts) { this->detected_remote_sensor_ = ts; }

  /// Transmit via ESPHome's built-in SomfyRtsProtocol.
  void send_command(uint32_t address, RtsCommand command, uint16_t rolling_code, uint8_t key, uint8_t send_times);

  void register_rx_callback(RtsRxCallback callback) { this->rx_callbacks_.push_back(std::move(callback)); }

  bool on_receive(remote_base::RemoteReceiveData data) override;

 protected:
  /// A held remote button repeats the same frame; report each press once.
  bool rx_is_duplicate_(const RtsDecodedFrame &frame);

  remote_transmitter::RemoteTransmitterComponent *remote_transmitter_{nullptr};
  text_sensor::TextSensor *detected_remote_sensor_{nullptr};
  std::vector<RtsRxCallback> rx_callbacks_;

  RtsDecodedFrame rx_last_frame_;
  uint32_t rx_last_ms_{0};
  bool rx_last_valid_{false};
};

}  // namespace somfy
}  // namespace esphome
