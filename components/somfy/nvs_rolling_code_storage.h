#pragma once

#include <cstdint>
#include <nvs.h>
#include <string>

namespace esphome {
namespace somfy {

/**
 * ESP32 NVS-backed rolling codes (2 bytes).
 * Code 0 is an error sentinel; never transmit when next_code() returns 0.
 */
class NVSRollingCodeStorage {
 public:
  NVSRollingCodeStorage(const char *name, const char *key, uint16_t initial_code = 1);
  ~NVSRollingCodeStorage();

  /// Next rolling code, persisted before it is returned. Returns 0 on error or exhaustion.
  uint16_t next_code();

  /// The code next_code() would return, without consuming it. Returns 0 on error or exhaustion.
  uint16_t peek_next_code();

 private:
  static bool ensure_nvs_initialized_();
  bool open_();
  bool read_next_(uint16_t &code);

  std::string name_;
  std::string key_;
  nvs_handle_t handle_{0};
  bool opened_{false};
  uint16_t initial_code_{1};
};

}  // namespace somfy
}  // namespace esphome
