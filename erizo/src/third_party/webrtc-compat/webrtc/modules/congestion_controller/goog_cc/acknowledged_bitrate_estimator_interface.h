#pragma once

#include <memory>
#include <vector>

#include "absl/types/optional.h"
#include "webrtc/api/transport/network_types.h"
#include "webrtc/api/units/data_rate.h"

namespace webrtc {

class AcknowledgedBitrateEstimatorInterface {
 public:
  static std::unique_ptr<AcknowledgedBitrateEstimatorInterface> Create(const void* key_value_config);
  virtual ~AcknowledgedBitrateEstimatorInterface() {}

  virtual void IncomingPacketFeedbackVector(
      const std::vector<PacketResult>& packet_feedback_vector) = 0;
  virtual absl::optional<DataRate> bitrate() const = 0;
  virtual absl::optional<DataRate> PeekRate() const = 0;
};

}  // namespace webrtc
