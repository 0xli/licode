#pragma once

#include <cstdint>

namespace webrtc {

class Clock {
 public:
  virtual ~Clock() {}
  virtual int64_t TimeInMilliseconds() = 0;
  static Clock* GetRealTimeClock();
};

}  // namespace webrtc
