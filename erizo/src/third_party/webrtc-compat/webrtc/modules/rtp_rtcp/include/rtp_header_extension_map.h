#pragma once

#include <array>
#include <cstdint>

#include "webrtc/api/rtp_headers.h"
#include "webrtc/modules/rtp_rtcp/include/rtp_rtcp_defines.h"

namespace webrtc {

class RtpHeaderExtensionMap {
 public:
  RtpHeaderExtensionMap();

  bool RegisterByType(int id, RTPExtensionType type);
  bool IsRegistered(RTPExtensionType type) const;
  int GetId(RTPExtensionType type) const;

  void ParseExtensions(const uint8_t* packet, size_t length, RTPHeader* header) const;

 private:
  std::array<int, kRtpExtensionNumberOfExtensions> ids_;
};

}  // namespace webrtc
