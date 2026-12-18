#pragma once

#include <memory>

#include "absl/types/optional.h"
#include "webrtc/api/transport/network_types.h"
#include "webrtc/api/units/timestamp.h"
#include "webrtc/modules/rtp_rtcp/include/rtp_rtcp_defines.h"
#include "webrtc/modules/rtp_rtcp/source/rtcp_packet/transport_feedback.h"
#include "webrtc/rtc_base/network/sent_packet.h"

namespace webrtc {

class TransportFeedbackAdapter {
 public:
  TransportFeedbackAdapter();
  ~TransportFeedbackAdapter();

  void AddPacket(const RtpPacketSendInfo& packet_info,
                 size_t overhead_bytes,
                 Timestamp creation_time);
  absl::optional<SentPacket> ProcessSentPacket(const rtc::SentPacket& sent_packet);
  absl::optional<TransportPacketsFeedback> ProcessTransportFeedback(
      const rtcp::TransportFeedback& feedback,
      Timestamp feedback_receive_time);

 private:
  class Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace webrtc
