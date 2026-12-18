#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace webrtc {

class Buffer {
 public:
  const uint8_t* data() const { return data_.data(); }
  size_t size() const { return data_.size(); }
  void assign(const uint8_t* data, size_t size) { data_.assign(data, data + size); }

 private:
  std::vector<uint8_t> data_;
};

namespace rtcp {

class TransportFeedback {
 public:
  static std::unique_ptr<TransportFeedback> ParseFrom(const uint8_t* buffer, size_t length);
  Buffer Build() const;

 private:
  std::vector<uint8_t> raw_;
};

}  // namespace rtcp
}  // namespace webrtc
