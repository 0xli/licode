#pragma once

#include <cstdint>
#include <limits>

#include "webrtc/api/units/time_delta.h"

namespace webrtc {

class Timestamp {
 public:
  Timestamp() = delete;

  static constexpr Timestamp Millis(int64_t ms) { return Timestamp(ms, false); }
  static constexpr Timestamp Micros(int64_t us) { return Timestamp(us / 1000, false); }
  static constexpr Timestamp PlusInfinity() {
    return Timestamp(std::numeric_limits<int64_t>::max(), true);
  }

  constexpr int64_t ms() const { return ms_; }
  constexpr bool IsPlusInfinity() const { return infinite_; }

 private:
  constexpr Timestamp(int64_t ms, bool infinite) : ms_(ms), infinite_(infinite) {}
  int64_t ms_;
  bool infinite_;
};

}  // namespace webrtc
