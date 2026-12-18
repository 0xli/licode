#pragma once

#include <cstdint>
#include <memory>

#include "absl/types/optional.h"
#include "webrtc/api/transport/network_types.h"
#include "webrtc/api/units/data_rate.h"
#include "webrtc/api/units/time_delta.h"
#include "webrtc/api/units/timestamp.h"

namespace webrtc {

class FieldTrialsView;

class SendSideBandwidthEstimation {
 public:
  explicit SendSideBandwidthEstimation(const void* key_value_config);
  ~SendSideBandwidthEstimation();

  DataRate target_rate() const;
  DataRate GetEstimatedLinkCapacity() const;
  void UpdateEstimate(Timestamp at_time);
  void OnSentPacket(const SentPacket& sent_packet);
  void UpdateReceiverEstimate(Timestamp at_time, DataRate bandwidth);
  void UpdatePacketsLost(int64_t packets_lost, int64_t number_of_packets, Timestamp at_time);
  void UpdateRtt(TimeDelta rtt, Timestamp at_time);
  void SetBitrates(absl::optional<DataRate> send_bitrate,
                   DataRate min_bitrate,
                   DataRate max_bitrate,
                   Timestamp at_time);
  void SetAcknowledgedRate(absl::optional<DataRate> acknowledged_rate, Timestamp at_time);
  void IncomingPacketFeedbackVector(const TransportPacketsFeedback& report);

 private:
  class Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace webrtc
