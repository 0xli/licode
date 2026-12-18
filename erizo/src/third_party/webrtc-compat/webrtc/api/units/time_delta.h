#pragma once

#include <cstdint>

namespace webrtc {

class TimeDelta {
 public:
  constexpr TimeDelta() : ms_(0) {}

  static constexpr TimeDelta Millis(int64_t ms) { return TimeDelta(ms); }
  static constexpr TimeDelta Micros(int64_t us) { return TimeDelta(us / 1000); }
  static constexpr TimeDelta Seconds(int64_t seconds) { return TimeDelta(seconds * 1000); }

  constexpr int64_t ms() const { return ms_; }
  constexpr int64_t us() const { return ms_ * 1000; }

 private:
  explicit constexpr TimeDelta(int64_t ms) : ms_(ms) {}
  int64_t ms_;
};

}  // namespace webrtc
