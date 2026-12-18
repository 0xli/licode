#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "webrtc/api/rtp_headers.h"
#include "webrtc/system_wrappers/include/clock.h"

namespace webrtc {

class RemoteBitrateObserver {
 public:
  virtual void OnReceiveBitrateChanged(const std::vector<uint32_t>& ssrcs,
                                       uint32_t bitrate) = 0;
  virtual ~RemoteBitrateObserver() {}
};

class RemoteBitrateEstimator {
 public:
  virtual ~RemoteBitrateEstimator() {}

  virtual void IncomingPacket(int64_t arrival_time_ms,
                              size_t payload_size,
                              const RTPHeader& header) = 0;
  virtual void Process() = 0;
  virtual int64_t TimeUntilNextProcess() = 0;
  virtual void OnRttUpdate(int64_t avg_rtt_ms, int64_t max_rtt_ms) = 0;
  virtual void RemoveStream(uint32_t ssrc) = 0;
  virtual bool LatestEstimate(std::vector<uint32_t>* ssrcs,
                              uint32_t* bitrate_bps) const = 0;
  virtual void SetMinBitrate(int min_bitrate_bps) = 0;
};

}  // namespace webrtc
