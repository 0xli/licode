#pragma once

#include <cstdint>

namespace rtc {

struct PacketInfo {
  size_t packet_size_bytes = 0;
};

struct SentPacket {
  SentPacket() = default;
  SentPacket(int64_t packet_id, int64_t send_time_ms)
      : packet_id(packet_id), send_time_ms(send_time_ms) {}

  int64_t packet_id = -1;
  int64_t send_time_ms = -1;
  PacketInfo info;
};

}  // namespace rtc
