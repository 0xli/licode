#ifndef ERIZO_SRC_ERIZO_WEBRTC_ADAPTER_M159_BRIDGE_H_
#define ERIZO_SRC_ERIZO_WEBRTC_ADAPTER_M159_BRIDGE_H_

#include <cstddef>
#include <cstdint>
#include <string>

namespace licode_m159 {

using RecoveredFn = void (*)(void* ctx, const uint8_t* packet, size_t length);
using BitrateFn = void (*)(void* ctx, const uint32_t* ssrcs, size_t ssrc_count, uint32_t bitrate);

struct PacketFeedback {
  int64_t send_time_ms = 0;
  int64_t receive_time_ms = 0;
  int64_t size_bytes = 0;
  int64_t sequence_number = 0;
  bool received = false;
};

void* ClockRealtime();
int64_t ClockNowMs(void* clock);

void* FieldTrialsCreate(const std::string& trials);
void FieldTrialsDestroy(void* trials);
std::string FieldTrialsLookup(void* trials, const std::string& key);

void* UlpfecCreate(uint32_t ssrc, int payload_type, void* clock, void* ctx, RecoveredFn callback);
void UlpfecDestroy(void* fec);
// Returns true when the RED packet was accepted.
bool UlpfecAddRed(void* fec, const uint8_t* packet, size_t length);
void UlpfecProcess(void* fec);

void* RbeCreate(bool abs_send_time, void* clock, void* ctx, BitrateFn callback);
void RbeDestroy(void* rbe);
void RbeIncomingPacket(void* rbe, int64_t arrival_time_ms, const uint8_t* packet, size_t length,
                       const int* extension_ids, size_t extension_id_count);
int64_t RbeProcess(void* rbe);
void RbeOnRttUpdate(void* rbe, int64_t avg_rtt_ms, int64_t max_rtt_ms);
void RbeRemoveStream(void* rbe, uint32_t ssrc);
bool RbeLatestEstimate(void* rbe, uint32_t* bitrate_bps);

void* SendSideCreate(const std::string& trials);
void SendSideDestroy(void* bwe);
int64_t SendSideTargetRateBps(void* bwe);
void SendSideUpdateEstimate(void* bwe, int64_t at_time_ms);
void SendSideOnSentPacket(void* bwe, int64_t send_time_ms, int64_t size_bytes, int64_t sequence_number);
void SendSideUpdateReceiverEstimate(void* bwe, int64_t at_time_ms, int64_t bandwidth_bps);
void SendSideUpdatePacketsLost(void* bwe, int64_t packets_lost, int64_t packets, int64_t at_time_ms);
void SendSideUpdateRtt(void* bwe, int64_t rtt_ms, int64_t at_time_ms);
void SendSideSetBitrates(void* bwe, bool has_send, int64_t send_bps, int64_t min_bps, int64_t max_bps,
                         int64_t at_time_ms);
void SendSideSetAcknowledgedRate(void* bwe, bool has_rate, int64_t rate_bps, int64_t at_time_ms);
void SendSideOnTransportFeedback(void* bwe, const PacketFeedback* packets, size_t count,
                                 int64_t feedback_time_ms);

void* AckCreate(const std::string& trials);
void AckDestroy(void* ack);
void AckIncoming(void* ack, const PacketFeedback* packets, size_t count);
bool AckBitrate(void* ack, int64_t* bps);
bool AckPeekRate(void* ack, int64_t* bps);

void* TwccCreate();
void TwccDestroy(void* twcc);
void TwccAddPacket(void* twcc, uint32_t ssrc, uint16_t rtp_sequence, int64_t transport_seq,
                   size_t length, int64_t creation_time_ms);
bool TwccProcessSent(void* twcc, int64_t packet_id, int64_t send_time_ms, size_t packet_size,
                     int64_t* out_send_time_ms, int64_t* out_size_bytes, int64_t* out_sequence);
// Returns opaque report owned by the adapter until next call.
void* TwccProcessFeedback(void* twcc, const uint8_t* rtcp, size_t length, int64_t receive_time_ms);
int64_t TwccFeedbackTimeMs(void* report);
size_t TwccFeedbackPacketCount(void* report);
bool TwccFeedbackPacket(void* report, size_t index, PacketFeedback* out);

}  // namespace licode_m159

#endif  // ERIZO_SRC_ERIZO_WEBRTC_ADAPTER_M159_BRIDGE_H_
