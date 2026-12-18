#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "webrtc/api/rtp_headers.h"
#include "webrtc/modules/rtp_rtcp/include/rtp_header_extension_map.h"

namespace webrtc {

class RtpPacket {
 public:
  using ExtensionManager = RtpHeaderExtensionMap;
};

class RtpPacketReceived {
 public:
  RtpPacketReceived();
  explicit RtpPacketReceived(const RtpHeaderExtensionMap* extensions);

  bool Parse(const uint8_t* buffer, size_t length);
  bool ParseBuffer(const uint8_t* buffer, size_t length);
  void GetHeader(RTPHeader* header) const;

  const uint8_t* data() const { return data_.data(); }
  size_t size() const { return data_.size(); }
  int64_t arrival_time_ms() const { return arrival_time_ms_; }
  void set_arrival_time_ms(int64_t arrival_time_ms) { arrival_time_ms_ = arrival_time_ms; }

 private:
  const RtpHeaderExtensionMap* extensions_;
  std::vector<uint8_t> data_;
  RTPHeader header_;
  bool parsed_;
  int64_t arrival_time_ms_;
};

}  // namespace webrtc
