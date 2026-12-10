#include "cover.h"

#include <cinttypes>
#include <cstdio>

#include "esphome/components/text_sensor/text_sensor.h"
#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"
#include "esphome/core/log.h"

namespace esphome {
namespace somfy {

using namespace esphome::cover;

static const char *const TAG = "somfy.cover";

static constexpr uint32_t PUBLISH_INTERVAL_MS = 500;

void SomfyCover::setup() {
  this->storage_ =
      std::make_unique<NVSRollingCodeStorage>(this->storage_namespace_, this->storage_key_, this->initial_rolling_code_);

  this->publish_rolling_code_();

  if (!this->receive_remote_codes_.empty())
    this->hub_->register_rx_callback([this](const RtsDecodedFrame &frame) { this->on_rts_frame_(frame); });

  if (this->prog_button_ != nullptr)
    this->prog_button_->add_on_press_callback([this]() { this->send_command_(RtsCommand::Prog); });

  auto restore = this->restore_state_();
  if (restore.has_value()) {
    restore->apply(this);
  } else {
    this->position = 0.5f;
  }
}

void SomfyCover::dump_config() {
  LOG_COVER("", "Somfy RTS Cover", this);
  ESP_LOGCONFIG(TAG,
                "  Remote: 0x%06" PRIX32 "\n"
                "  Open Duration: %.1fs\n"
                "  Close Duration: %.1fs\n"
                "  Allowed remotes: %u",
                this->remote_code_, this->open_duration_ / 1e3f, this->close_duration_ / 1e3f,
                static_cast<unsigned>(this->receive_remote_codes_.size()));
}

CoverTraits SomfyCover::get_traits() {
  auto traits = CoverTraits();
  traits.set_supports_stop(true);
  traits.set_supports_position(true);
  traits.set_supports_toggle(true);
  traits.set_is_assumed_state(true);
  return traits;
}

void SomfyCover::loop() {
  // Only needed while moving; start_direction_() / track_external_() re-enable it.
  if (this->current_operation == COVER_OPERATION_IDLE) {
    this->disable_loop();
    return;
  }

  this->recompute_position_();

  if (this->is_at_target_()) {
    // Fully open/closed: the motor stops itself at its limit, so no stop command is needed.
    if (this->target_position_ == COVER_OPEN || this->target_position_ == COVER_CLOSED) {
      this->current_operation = COVER_OPERATION_IDLE;
    } else {
      this->start_direction_(COVER_OPERATION_IDLE);
    }
    this->publish_state();
    return;
  }

  const uint32_t now = millis();
  if (now - this->last_publish_time_ >= PUBLISH_INTERVAL_MS) {
    this->publish_state(false);
    this->last_publish_time_ = now;
  }
}

void SomfyCover::control(const CoverCall &call) {
  if (call.get_stop()) {
    this->start_direction_(COVER_OPERATION_IDLE);
    this->publish_state();
  }

  if (call.get_toggle().has_value()) {
    if (this->current_operation != COVER_OPERATION_IDLE) {
      this->start_direction_(COVER_OPERATION_IDLE);
      this->publish_state();
    } else if (this->position == COVER_CLOSED || this->last_operation_ == COVER_OPERATION_CLOSING) {
      this->target_position_ = COVER_OPEN;
      this->start_direction_(COVER_OPERATION_OPENING);
    } else {
      this->target_position_ = COVER_CLOSED;
      this->start_direction_(COVER_OPERATION_CLOSING);
    }
  }

  auto pos_val = call.get_position();
  if (!pos_val.has_value())
    return;

  const float pos = *pos_val;
  const bool is_endpoint = pos == COVER_OPEN || pos == COVER_CLOSED;
  if (pos == this->position && !is_endpoint)
    return;

  // Re-send open/close even when the estimate already says we are there: the estimate is assumed.
  this->target_position_ = pos;
  this->start_direction_(pos < this->position || (pos == this->position && pos == COVER_CLOSED)
                             ? COVER_OPERATION_CLOSING
                             : COVER_OPERATION_OPENING);
}

void SomfyCover::start_direction_(CoverOperation dir) {
  if (dir == this->current_operation && dir != COVER_OPERATION_IDLE)
    return;

  this->recompute_position_();
  this->current_operation = dir;
  if (dir != COVER_OPERATION_IDLE)
    this->enable_loop();

  switch (dir) {
    case COVER_OPERATION_OPENING:
      this->last_operation_ = dir;
      this->send_command_(RtsCommand::Up);
      break;
    case COVER_OPERATION_CLOSING:
      this->last_operation_ = dir;
      this->send_command_(RtsCommand::Down);
      break;
    default:
      this->send_command_(RtsCommand::My);
      break;
  }
}

/// A physical remote is driving the motor: follow along without transmitting.
void SomfyCover::track_external_(CoverOperation dir) {
  this->recompute_position_();
  this->current_operation = dir;
  if (dir != COVER_OPERATION_IDLE) {
    this->enable_loop();
    this->last_operation_ = dir;
    this->target_position_ = dir == COVER_OPERATION_OPENING ? COVER_OPEN : COVER_CLOSED;
  }
  this->publish_state();
}

void SomfyCover::recompute_position_() {
  const uint32_t now = millis();
  if (this->current_operation != COVER_OPERATION_IDLE) {
    const bool opening = this->current_operation == COVER_OPERATION_OPENING;
    const float duration = opening ? this->open_duration_ : this->close_duration_;
    const float delta = static_cast<float>(now - this->last_recompute_time_) / duration;
    this->position = clamp(this->position + (opening ? delta : -delta), 0.0f, 1.0f);
  }
  this->last_recompute_time_ = now;
}

bool SomfyCover::is_at_target_() const {
  switch (this->current_operation) {
    case COVER_OPERATION_OPENING:
      return this->position >= this->target_position_;
    case COVER_OPERATION_CLOSING:
      return this->position <= this->target_position_;
    default:
      return true;
  }
}

void SomfyCover::publish_rolling_code_() {
  if (this->rolling_code_sensor_ == nullptr)
    return;
  const uint16_t code = this->storage_->peek_next_code();
  if (code == 0)
    return;
  char buf[8];
  snprintf(buf, sizeof(buf), "%" PRIu16, code);
  this->rolling_code_sensor_->publish_state(buf);
}

void SomfyCover::send_command_(RtsCommand command) {
  ESP_LOGD(TAG, "TX %s remote=0x%06" PRIX32, rts_command_name(command), this->remote_code_);
  const uint16_t rolling_code = this->storage_->next_code();
  if (rolling_code == 0) {
    ESP_LOGE(TAG, "TX aborted: rolling-code storage unavailable or exhausted");
    return;
  }
  this->hub_->send_command(this->remote_code_, command, rolling_code, this->encryption_key_, this->repeat_count_);
  this->publish_rolling_code_();
}

void SomfyCover::on_rts_frame_(const RtsDecodedFrame &frame) {
  if (!this->is_allowed_remote_(frame.remote_code))
    return;

  switch (frame.command) {
    case RtsCommand::Up:
      this->track_external_(COVER_OPERATION_OPENING);
      break;
    case RtsCommand::Down:
      this->track_external_(COVER_OPERATION_CLOSING);
      break;
    case RtsCommand::My:
      this->track_external_(COVER_OPERATION_IDLE);
      break;
    default:
      break;
  }
}

}  // namespace somfy
}  // namespace esphome
