// Host-side tests for the RTS frame decoder (components/somfy/rts_decoder.h).
//
// Build and run from the repo root:  make test
//
// The encoder below mirrors ESPHome's remote_base::SomfyRtsProtocol (checksum, obfuscation,
// Manchester levels) and merges adjacent same-level half-symbols the way a receiver reports
// them. Only code in this repo is tested; ESPHome itself is not.

#include <cstdio>
#include <random>
#include <string>
#include <vector>

#include "rts_decoder.h"

using namespace esphome::somfy;

namespace {

// ---------------------------------------------------------------------------
// Test encoder
// ---------------------------------------------------------------------------

struct Segment {
  bool mark;
  int32_t us;
};

struct EncodeOptions {
  bool wakeup{true};     // first frames start with a wakeup pulse; repeats do not
  int hw_sync_pairs{2};  // first frame: 2 pairs, repeats: 7 pairs
  bool idle{true};       // trailing idle gap, as remote_receiver reports it
  bool bad_checksum{false};
};

void add(std::vector<Segment> &segs, bool mark, int32_t us) {
  if (!segs.empty() && segs.back().mark == mark)
    segs.back().us += us;
  else
    segs.push_back({mark, us});
}

std::vector<int32_t> encode(uint32_t remote, uint16_t rolling, uint8_t command, uint8_t key = 0xA0,
                            const EncodeOptions &opt = {}) {
  uint8_t frame[7];
  frame[0] = key;
  frame[1] = static_cast<uint8_t>(command << 4);
  frame[2] = rolling >> 8;
  frame[3] = rolling & 0xFF;
  frame[4] = (remote >> 16) & 0xFF;
  frame[5] = (remote >> 8) & 0xFF;
  frame[6] = remote & 0xFF;

  uint8_t crc = 0;
  for (uint8_t b : frame)
    crc ^= (b >> 4) ^ (b & 0xF);
  if (opt.bad_checksum)
    crc ^= 0x1;
  frame[1] |= crc & 0x0F;
  for (int i = 1; i < 7; i++)
    frame[i] ^= frame[i - 1];

  std::vector<Segment> segs;
  if (opt.wakeup) {
    add(segs, true, 9415);
    add(segs, false, 89565);
  }
  for (int i = 0; i < opt.hw_sync_pairs; i++) {
    add(segs, true, 2560);
    add(segs, false, 2560);
  }
  add(segs, true, 4550);  // software sync
  add(segs, false, 604);
  for (uint8_t b : frame) {
    for (int y = 7; y >= 0; y--) {
      const bool one = b & (1 << y);
      add(segs, !one, 604);  // 1 = space then mark, 0 = mark then space
      add(segs, one, 604);
    }
  }
  if (opt.idle)
    add(segs, false, 30000);

  std::vector<int32_t> out;
  for (const auto &s : segs)
    out.push_back(s.mark ? s.us : -s.us);
  return out;
}

std::vector<int32_t> concat(std::vector<int32_t> a, const std::vector<int32_t> &b) {
  a.insert(a.end(), b.begin(), b.end());
  return a;
}

std::vector<int32_t> scaled(const std::vector<int32_t> &t, float factor) {
  std::vector<int32_t> out;
  for (int32_t v : t)
    out.push_back(static_cast<int32_t>(v * factor));
  return out;
}

// ---------------------------------------------------------------------------
// Minimal test harness
// ---------------------------------------------------------------------------

int failures = 0;

#define CHECK(cond)                                                \
  do {                                                             \
    if (!(cond)) {                                                 \
      std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
      failures++;                                                  \
    }                                                              \
  } while (0)

bool decodes_as(const std::vector<int32_t> &t, uint32_t remote, uint16_t rolling, uint8_t command) {
  RtsDecodedFrame out;
  return decode_rts_frame(t, out) && out.remote_code == remote && out.rolling_code == rolling &&
         static_cast<uint8_t>(out.command) == command;
}

// ---------------------------------------------------------------------------
// Tests
// ---------------------------------------------------------------------------

void test_known_frame() {
  CHECK(decodes_as(encode(0x654321, 0x1234, 0x2), 0x654321, 0x1234, 0x2));
}

void test_every_command_nibble() {
  for (uint8_t cmd = 0; cmd <= 0xF; cmd++)
    CHECK(decodes_as(encode(0xABCDEF, 0x0102, cmd), 0xABCDEF, 0x0102, cmd));
}

void test_field_boundaries() {
  const uint32_t remotes[] = {0x000001, 0x000100, 0x010000, 0xFFFFFF, 0x800000, 0x000000};
  const uint16_t rollings[] = {0x0000, 0x0001, 0x00FF, 0x0100, 0x7FFF, 0x8000, 0xFFFF};
  for (uint32_t remote : remotes)
    for (uint16_t rolling : rollings)
      CHECK(decodes_as(encode(remote, rolling, 0x4), remote, rolling, 0x4));
}

void test_random_round_trip() {
  std::mt19937 rng(12345);
  for (int n = 0; n < 4000; n++) {
    const uint32_t remote = rng() & 0xFFFFFF;
    const uint16_t rolling = rng() & 0xFFFF;
    const uint8_t cmd = 1 + rng() % 0xF;
    const uint8_t key = 0xA0 | (rng() & 0x0F);
    EncodeOptions opt;
    opt.idle = rng() % 2;
    CHECK(decodes_as(encode(remote, rolling, cmd, key, opt), remote, rolling, cmd));
  }
}

void test_repeat_frame_format() {
  // Physical remotes repeat without the wakeup pulse and with 7 hardware sync pairs.
  EncodeOptions repeat;
  repeat.wakeup = false;
  repeat.hw_sync_pairs = 7;
  CHECK(decodes_as(encode(0x654321, 0x1234, 0x2, 0xA0, repeat), 0x654321, 0x1234, 0x2));
}

void test_timing_jitter_within_tolerance() {
  std::mt19937 rng(777);
  std::uniform_real_distribution<float> jitter(0.8f, 1.2f);
  for (int n = 0; n < 1000; n++) {
    auto t = encode(0x123456, static_cast<uint16_t>(rng()), 0x2);
    for (auto &v : t)
      v = static_cast<int32_t>(v * jitter(rng));
    RtsDecodedFrame out;
    CHECK(decode_rts_frame(t, out) && out.remote_code == 0x123456);
  }
}

void test_timing_far_out_of_tolerance() {
  RtsDecodedFrame out;
  const auto t = encode(0x123456, 0x0042, 0x2);
  CHECK(!decode_rts_frame(scaled(t, 0.5f), out));
  CHECK(!decode_rts_frame(scaled(t, 1.6f), out));
}

void test_leading_noise_is_skipped() {
  const std::vector<int32_t> junk = {300, -5000, 1500, -700, 220, -9000, 3000, -150, 800};
  CHECK(decodes_as(concat(junk, encode(0x123456, 0x0042, 0x2)), 0x123456, 0x0042, 0x2));
}

void test_recovers_after_truncated_frame() {
  auto partial = encode(0x111111, 0x0001, 0x2);
  partial.resize(40);  // cut off mid-data
  CHECK(decodes_as(concat(partial, encode(0x222222, 0x0002, 0x4)), 0x222222, 0x0002, 0x4));
}

void test_first_frame_wins_when_buffer_has_two() {
  CHECK(decodes_as(concat(encode(0x111111, 0x0001, 0x2), encode(0x222222, 0x0002, 0x4)), 0x111111, 0x0001,
                   0x2));
}

void test_rejects_bad_checksum() {
  RtsDecodedFrame out;
  EncodeOptions bad;
  bad.bad_checksum = true;
  CHECK(!decode_rts_frame(encode(0x123456, 0x0042, 0x2, 0xA0, bad), out));
}

void test_rejects_insufficient_hardware_sync() {
  RtsDecodedFrame out;
  EncodeOptions weak;
  weak.wakeup = false;
  weak.hw_sync_pairs = 1;
  CHECK(!decode_rts_frame(encode(0x123456, 0x0042, 0x2, 0xA0, weak), out));
}

void test_rejects_short_and_truncated_buffers() {
  RtsDecodedFrame out;
  CHECK(!decode_rts_frame(std::vector<int32_t>{}, out));
  CHECK(!decode_rts_frame(std::vector<int32_t>(19, 640), out));

  auto t = encode(0x123456, 0x0042, 0x2);
  t.resize(t.size() / 2);
  CHECK(!decode_rts_frame(t, out));
}

void test_rejects_random_noise() {
  std::mt19937 rng(4242);
  RtsDecodedFrame out;
  int false_positives = 0;
  for (int n = 0; n < 2000; n++) {
    std::vector<int32_t> noise;
    for (int i = 0; i < 200; i++)
      noise.push_back((rng() % 2 ? 1 : -1) * static_cast<int32_t>(100 + rng() % 6000));
    if (decode_rts_frame(noise, out))
      false_positives++;
  }
  CHECK(false_positives == 0);
}

void test_command_names() {
  CHECK(std::string(rts_command_name(RtsCommand::My)) == "MY");
  CHECK(std::string(rts_command_name(RtsCommand::Up)) == "UP");
  CHECK(std::string(rts_command_name(RtsCommand::Down)) == "DOWN");
  CHECK(std::string(rts_command_name(RtsCommand::Prog)) == "PROG");
  CHECK(std::string(rts_command_name(static_cast<RtsCommand>(0xF))) == "UNKNOWN");
}

}  // namespace

int main() {
  struct Test {
    const char *name;
    void (*fn)();
  };
  const Test tests[] = {
      {"known frame", test_known_frame},
      {"every command nibble", test_every_command_nibble},
      {"field boundaries", test_field_boundaries},
      {"random round trip", test_random_round_trip},
      {"repeat frame format", test_repeat_frame_format},
      {"timing jitter within tolerance", test_timing_jitter_within_tolerance},
      {"timing far out of tolerance", test_timing_far_out_of_tolerance},
      {"leading noise is skipped", test_leading_noise_is_skipped},
      {"recovers after truncated frame", test_recovers_after_truncated_frame},
      {"first frame wins with two in buffer", test_first_frame_wins_when_buffer_has_two},
      {"rejects bad checksum", test_rejects_bad_checksum},
      {"rejects insufficient hardware sync", test_rejects_insufficient_hardware_sync},
      {"rejects short and truncated buffers", test_rejects_short_and_truncated_buffers},
      {"rejects random noise", test_rejects_random_noise},
      {"command names", test_command_names},
  };

  for (const auto &t : tests) {
    const int before = failures;
    t.fn();
    std::printf("%s %s\n", failures == before ? "ok  " : "FAIL", t.name);
  }
  std::printf(failures == 0 ? "\nall passed\n" : "\n%d check(s) failed\n", failures);
  return failures == 0 ? 0 : 1;
}
