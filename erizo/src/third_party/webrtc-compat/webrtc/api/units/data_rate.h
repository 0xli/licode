#pragma once

#include <cstdint>

namespace webrtc {

class DataRate {
 public:
  constexpr DataRate() : bps_(0) {}

  static constexpr DataRate BitsPerSec(int64_t bps) { return DataRate(bps); }
  static constexpr DataRate Zero() { return DataRate(0); }

  constexpr int64_t bps() const { return bps_; }

 private:
  explicit constexpr DataRate(int64_t bps) : bps_(bps) {}
  int64_t bps_;
};

}  // namespace webrtc
