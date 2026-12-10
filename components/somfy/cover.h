#pragma once

#include <algorithm>
#include <cstdint>
#include <memory>
#include <vector>

#include "esphome/components/button/button.h"
#include "esphome/components/cover/cover.h"
#include "esphome/core/component.h"
#include "hub.h"
#include "nvs_rolling_code_storage.h"

namespace esphome {
namespace somfy {

/// Time-based Somfy RTS cover. Position is dead-reckoned from open/close durations; commands
/// from allowed physical remotes are tracked the same way without re-transmitting.
class SomfyCover : public cover::Cover, public Component {
 public:
  void setup() override;
  void loop() override;
  void dump_config() override;
  cover::CoverTraits get_traits() override;

  void set_hub(SomfyHub *hub) { this->hub_ = hub; }
  void set_open_duration(uint32_t ms) { this->open_duration_ = ms; }
  void set_close_duration(uint32_t ms) { this->close_duration_ = ms; }
  void set_remote_code(uint32_t code) { this->remote_code_ = code; }
  void set_storage_namespace(const char *ns) { this->storage_namespace_ = ns; }
  void set_storage_key(const char *key) { this->storage_key_ = key; }
  void set_initial_rolling_code(uint16_t code) { this->initial_rolling_code_ = code; }
  void set_repeat_count(uint8_t count) { this->repeat_count_ = count; }
  void set_encryption_key(uint8_t key) { this->encryption_key_ = key; }
  void set_prog_button(button::Button *btn) { this->prog_button_ = btn; }
  void set_rolling_code_sensor(text_sensor::TextSensor *ts) { this->rolling_code_sensor_ = ts; }
  void add_receive_remote_code(uint32_t code) {
    auto it = std::lower_bound(this->receive_remote_codes_.begin(), this->receive_remote_codes_.end(), code);
    if (it == this->receive_remote_codes_.end() || *it != code)
      this->receive_remote_codes_.insert(it, code);
  }

 protected:
  void control(const cover::CoverCall &call) override;

  // Motion state machine.
  void start_direction_(cover::CoverOperation dir);
  void track_external_(cover::CoverOperation dir);
  void recompute_position_();
  bool is_at_target_() const;

  // Radio.
  void send_command_(RtsCommand command);
  void on_rts_frame_(const RtsDecodedFrame &frame);
  bool is_allowed_remote_(uint32_t code) const {
    return std::binary_search(this->receive_remote_codes_.begin(), this->receive_remote_codes_.end(), code);
  }

  /// Publish the stored next rolling code to the optional text sensor.
  void publish_rolling_code_();

  SomfyHub *hub_{nullptr};
  button::Button *prog_button_{nullptr};
  text_sensor::TextSensor *rolling_code_sensor_{nullptr};
  std::unique_ptr<NVSRollingCodeStorage> storage_;
  std::vector<uint32_t> receive_remote_codes_;

  uint32_t remote_code_{0};
  const char *storage_namespace_{nullptr};
  const char *storage_key_{nullptr};
  uint16_t initial_rolling_code_{1};
  uint8_t repeat_count_{4};
  uint8_t encryption_key_{0xA0};
  uint32_t open_duration_{0};
  uint32_t close_duration_{0};

  uint32_t last_recompute_time_{0};
  uint32_t last_publish_time_{0};
  float target_position_{0};
  cover::CoverOperation last_operation_{cover::COVER_OPERATION_OPENING};
};

}  // namespace somfy
}  // namespace esphome
