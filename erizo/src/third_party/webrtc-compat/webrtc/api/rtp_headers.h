#pragma once

#include <cstddef>
#include <cstdint>

namespace webrtc {

enum { kRtpCsrcSize = 15 };

struct RTPHeaderExtension {
  RTPHeaderExtension()
      : hasTransmissionTimeOffset(false),
        transmissionTimeOffset(0),
        hasAbsoluteSendTime(false),
        absoluteSendTime(0),
        hasTransportSequenceNumber(false),
        transportSequenceNumber(0),
        hasAudioLevel(false),
        voiceActivity(false),
        audioLevel(0),
        hasVideoRotation(false) {}

  bool hasTransmissionTimeOffset;
  int32_t transmissionTimeOffset;
  bool hasAbsoluteSendTime;
  uint32_t absoluteSendTime;
  bool hasTransportSequenceNumber;
  uint16_t transportSequenceNumber;
  bool hasAudioLevel;
  bool voiceActivity;
  uint8_t audioLevel;
  bool hasVideoRotation;
};

struct RTPHeader {
  RTPHeader()
      : markerBit(false),
        payloadType(0),
        sequenceNumber(0),
        timestamp(0),
        ssrc(0),
        numCSRCs(0),
        paddingLength(0),
        headerLength(0) {
    for (int i = 0; i < kRtpCsrcSize; ++i) {
      arrOfCSRCs[i] = 0;
    }
  }

  bool markerBit;
  uint8_t payloadType;
  uint16_t sequenceNumber;
  uint32_t timestamp;
  uint32_t ssrc;
  uint8_t numCSRCs;
  uint32_t arrOfCSRCs[kRtpCsrcSize];
  size_t paddingLength;
  size_t headerLength;
  RTPHeaderExtension extension;
};

}  // namespace webrtc
