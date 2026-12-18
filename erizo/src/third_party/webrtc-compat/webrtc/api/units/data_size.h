#pragma once

#include <cstdint>

namespace webrtc {

class DataSize {
 public:
  constexpr DataSize() : bytes_(0) {}

  static constexpr DataSize Bytes(int64_t bytes) { return DataSize(bytes); }
  static constexpr DataSize Zero() { return DataSize(0); }

  constexpr int64_t bytes() const { return bytes_; }

 private:
  explicit constexpr DataSize(int64_t bytes) : bytes_(bytes) {}
  int64_t bytes_;
};

}  // namespace webrtc
