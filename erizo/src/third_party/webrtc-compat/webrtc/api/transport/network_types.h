#pragma once

#include <cstdint>
#include <vector>

#include "webrtc/api/units/data_rate.h"
#include "webrtc/api/units/data_size.h"
#include "webrtc/api/units/timestamp.h"

namespace webrtc {

struct PacedPacketInfo {
  PacedPacketInfo() = default;
};

struct SentPacket {
  Timestamp send_time = Timestamp::PlusInfinity();
  DataSize size = DataSize::Zero();
  int64_t sequence_number = 0;
};

struct PacketResult {
  PacketResult() = default;

  bool IsReceived() const { return !receive_time.IsPlusInfinity(); }

  SentPacket sent_packet;
  Timestamp receive_time = Timestamp::PlusInfinity();
};

struct TransportPacketsFeedback {
  Timestamp feedback_time = Timestamp::PlusInfinity();
  std::vector<PacketResult> packet_feedbacks;

  std::vector<PacketResult> SortedByReceiveTime() const;
};

}  // namespace webrtc
