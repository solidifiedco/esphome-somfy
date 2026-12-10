#pragma once

#include <cstddef>
#include <cstdint>

namespace esphome {
namespace somfy {

enum class RtsCommand : uint8_t {
  My = 0x1,
  Up = 0x2,
  MyUp = 0x3,
  Down = 0x4,
  MyDown = 0x5,
  UpDown = 0x6,
  Prog = 0x8,
  SunFlag = 0x9,
  Flag = 0xA,
};

struct RtsDecodedFrame {
  uint32_t remote_code{0};
  uint16_t rolling_code{0};
  RtsCommand command{RtsCommand::My};
};

inline const char *rts_command_name(RtsCommand cmd) {
  switch (cmd) {
    case RtsCommand::My:
      return "MY";
    case RtsCommand::Up:
      return "UP";
    case RtsCommand::Down:
      return "DOWN";
    case RtsCommand::MyUp:
      return "MY_UP";
    case RtsCommand::MyDown:
      return "MY_DOWN";
    case RtsCommand::UpDown:
      return "UP_DOWN";
    case RtsCommand::Prog:
      return "PROG";
    case RtsCommand::SunFlag:
      return "SUN_FLAG";
    case RtsCommand::Flag:
      return "FLAG";
    default:
      return "UNKNOWN";
  }
}

namespace rts_rx {

// Nominal timings, slightly looser than the native TX half-bit of 604 us.
constexpr uint32_t SYMBOL_USEC = 640;
constexpr uint32_t SOFTWARE_SYNC_USEC = 4850;
constexpr float TOLERANCE_MIN = 0.7f;
constexpr float TOLERANCE_MAX = 1.3f;
constexpr uint8_t MIN_HARDWARE_SYNC_PULSES = 4;
constexpr uint8_t FRAME_BITS = 56;
constexpr size_t MIN_TIMINGS = 20;

constexpr uint32_t lo(uint32_t nominal) { return static_cast<uint32_t>(nominal * TOLERANCE_MIN); }
constexpr uint32_t hi(uint32_t nominal) { return static_cast<uint32_t>(nominal * TOLERANCE_MAX); }
constexpr bool within(uint32_t v, uint32_t nominal) { return v > lo(nominal) && v < hi(nominal); }

}  // namespace rts_rx

/// Decode one Somfy RTS frame from raw pulse timings (microseconds, sign = level).
/// `Timings` is any indexable container with size() (e.g. remote_base::RawTimings).
template<typename Timings> bool decode_rts_frame(const Timings &data, RtsDecodedFrame &out) {
  using namespace rts_rx;

  const size_t n = data.size();
  if (n < MIN_TIMINGS)
    return false;

  bool receiving = false;
  uint8_t payload[7]{};
  uint8_t hw_sync_count = 0;
  uint8_t bit_count = 0;
  uint8_t previous_bit = 0;
  bool waiting_half_symbol = false;

  auto reset = [&]() {
    receiving = false;
    hw_sync_count = 0;
    bit_count = 0;
    previous_bit = 0;
    waiting_half_symbol = false;
    for (auto &b : payload)
      b = 0;
  };
  auto push_bit = [&](uint8_t bit) {
    payload[bit_count / 8] |= static_cast<uint8_t>(bit << (7 - (bit_count % 8)));
    ++bit_count;
  };

  for (size_t i = 0; i < n; i++) {
    const int32_t raw = data[i];
    const uint32_t duration = static_cast<uint32_t>(raw < 0 ? -raw : raw);

    if (!receiving) {
      if (within(duration, SYMBOL_USEC * 4)) {
        ++hw_sync_count;
      } else if (hw_sync_count >= MIN_HARDWARE_SYNC_PULSES && within(duration, SOFTWARE_SYNC_USEC)) {
        reset();
        receiving = true;
      } else {
        hw_sync_count = 0;
      }
      continue;
    }

    if (within(duration, SYMBOL_USEC * 2) && !waiting_half_symbol) {
      previous_bit = 1 - previous_bit;
      push_bit(previous_bit);
    } else if (within(duration, SYMBOL_USEC)) {
      if (waiting_half_symbol)
        push_bit(previous_bit);
      waiting_half_symbol = !waiting_half_symbol;
    } else {
      // Not a valid data symbol: drop the partial frame and re-examine this pulse as sync.
      reset();
      --i;
      continue;
    }

    if (bit_count < FRAME_BITS)
      continue;

    uint8_t frame[7];
    frame[0] = payload[0];
    for (size_t k = 1; k < 7; k++)
      frame[k] = payload[k] ^ payload[k - 1];

    uint8_t checksum = 0;
    for (uint8_t k = 0; k < 7; k++)
      checksum ^= (k == 1) ? (frame[k] >> 4) : (frame[k] ^ (frame[k] >> 4));

    if ((checksum & 0x0F) == (frame[1] & 0x0F)) {
      out.command = static_cast<RtsCommand>(frame[1] >> 4);
      out.rolling_code = (static_cast<uint16_t>(frame[2]) << 8) | frame[3];
      out.remote_code =
          (static_cast<uint32_t>(frame[4]) << 16) | (static_cast<uint32_t>(frame[5]) << 8) | frame[6];
      return true;
    }
    reset();
  }

  return false;
}

}  // namespace somfy
}  // namespace esphome
