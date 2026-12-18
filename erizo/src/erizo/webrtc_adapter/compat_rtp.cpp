#include "webrtc/modules/rtp_rtcp/include/rtp_header_extension_map.h"
#include "webrtc/modules/rtp_rtcp/source/rtp_packet_received.h"

#include <algorithm>
#include <cstring>

namespace webrtc {

RtpHeaderExtensionMap::RtpHeaderExtensionMap() {
  ids_.fill(0);
}

bool RtpHeaderExtensionMap::RegisterByType(int id, RTPExtensionType type) {
  if (type <= kRtpExtensionNone || type >= kRtpExtensionNumberOfExtensions) {
    return false;
  }
  ids_[type] = id;
  return true;
}

bool RtpHeaderExtensionMap::IsRegistered(RTPExtensionType type) const {
  if (type <= kRtpExtensionNone || type >= kRtpExtensionNumberOfExtensions) {
    return false;
  }
  return ids_[type] != 0;
}

int RtpHeaderExtensionMap::GetId(RTPExtensionType type) const {
  if (type <= kRtpExtensionNone || type >= kRtpExtensionNumberOfExtensions) {
    return 0;
  }
  return ids_[type];
}

void RtpHeaderExtensionMap::ParseExtensions(const uint8_t* packet, size_t length, RTPHeader* header) const {
  header->extension.hasAbsoluteSendTime = false;
  header->extension.hasTransmissionTimeOffset = false;
  header->extension.hasTransportSequenceNumber = false;
  if (length < 12) {
    return;
  }
  const bool has_extension = (packet[0] & 0x10) != 0;
  const uint8_t csrc_count = packet[0] & 0x0f;
  size_t offset = 12 + 4u * csrc_count;
  if (!has_extension || length < offset + 4) {
    return;
  }
  const uint16_t profile = static_cast<uint16_t>((packet[offset] << 8) | packet[offset + 1]);
  const uint16_t ext_words = static_cast<uint16_t>((packet[offset + 2] << 8) | packet[offset + 3]);
  offset += 4;
  const size_t ext_bytes = static_cast<size_t>(ext_words) * 4;
  if (length < offset + ext_bytes) {
    return;
  }
  const uint8_t* ext = packet + offset;
  size_t pos = 0;
  const int abs_id = GetId(kRtpExtensionAbsoluteSendTime);
  const int toffset_id = GetId(kRtpExtensionTransmissionTimeOffset);
  const int twcc_id = GetId(kRtpExtensionTransportSequenceNumber);
  if (profile == 0xBEDE) {
    while (pos < ext_bytes) {
      const uint8_t tag = ext[pos];
      if (tag == 0) {
        ++pos;
        continue;
      }
      const int id = tag >> 4;
      const int len = (tag & 0x0f) + 1;
      ++pos;
      if (pos + len > ext_bytes) {
        break;
      }
      if (id == abs_id && len >= 3) {
        header->extension.hasAbsoluteSendTime = true;
        header->extension.absoluteSendTime =
            (static_cast<uint32_t>(ext[pos]) << 16) |
            (static_cast<uint32_t>(ext[pos + 1]) << 8) |
            ext[pos + 2];
      } else if (id == toffset_id && len >= 3) {
        header->extension.hasTransmissionTimeOffset = true;
      } else if (id == twcc_id && len >= 2) {
        header->extension.hasTransportSequenceNumber = true;
        header->extension.transportSequenceNumber =
            static_cast<uint16_t>((ext[pos] << 8) | ext[pos + 1]);
      }
      pos += len;
    }
  } else if ((profile & 0xFFF0) == 0x1000) {
    while (pos + 1 < ext_bytes) {
      const int id = ext[pos];
      const int len = ext[pos + 1];
      pos += 2;
      if (id == 0 && len == 0) {
        continue;
      }
      if (pos + len > ext_bytes) {
        break;
      }
      if (id == abs_id && len >= 3) {
        header->extension.hasAbsoluteSendTime = true;
        header->extension.absoluteSendTime =
            (static_cast<uint32_t>(ext[pos]) << 16) |
            (static_cast<uint32_t>(ext[pos + 1]) << 8) |
            ext[pos + 2];
      }
      pos += len;
    }
  }
}

RtpPacketReceived::RtpPacketReceived()
    : extensions_(nullptr), parsed_(false), arrival_time_ms_(0) {}

RtpPacketReceived::RtpPacketReceived(const RtpHeaderExtensionMap* extensions)
    : extensions_(extensions), parsed_(false), arrival_time_ms_(0) {}

bool RtpPacketReceived::Parse(const uint8_t* buffer, size_t length) {
  return ParseBuffer(buffer, length);
}

bool RtpPacketReceived::ParseBuffer(const uint8_t* buffer, size_t length) {
  parsed_ = false;
  data_.assign(buffer, buffer + length);
  if (length < 12 || (buffer[0] >> 6) != 2) {
    return false;
  }
  header_ = RTPHeader();
  header_.markerBit = (buffer[1] & 0x80) != 0;
  header_.payloadType = buffer[1] & 0x7f;
  header_.sequenceNumber = static_cast<uint16_t>((buffer[2] << 8) | buffer[3]);
  header_.timestamp = (static_cast<uint32_t>(buffer[4]) << 24) |
                      (static_cast<uint32_t>(buffer[5]) << 16) |
                      (static_cast<uint32_t>(buffer[6]) << 8) |
                      buffer[7];
  header_.ssrc = (static_cast<uint32_t>(buffer[8]) << 24) |
                 (static_cast<uint32_t>(buffer[9]) << 16) |
                 (static_cast<uint32_t>(buffer[10]) << 8) |
                 buffer[11];
  header_.numCSRCs = buffer[0] & 0x0f;
  header_.headerLength = 12 + 4u * header_.numCSRCs;
  if (extensions_) {
    extensions_->ParseExtensions(buffer, length, &header_);
  }
  parsed_ = true;
  return true;
}

void RtpPacketReceived::GetHeader(RTPHeader* header) const {
  *header = header_;
}

}  // namespace webrtc
