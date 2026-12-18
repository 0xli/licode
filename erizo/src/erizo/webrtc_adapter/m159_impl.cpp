#include "webrtc_adapter/m159_bridge.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "api/environment/environment_factory.h"
#include "api/field_trials.h"
#include "api/rtc_event_log/rtc_event_log.h"
#include "api/rtp_header_extension_id.h"
#include "api/transport/bandwidth_usage.h"
#include "api/transport/network_types.h"
#include "api/units/data_rate.h"
#include "api/units/data_size.h"
#include "api/units/time_delta.h"
#include "api/units/timestamp.h"
#include "modules/congestion_controller/goog_cc/acknowledged_bitrate_estimator_interface.h"
#include "modules/congestion_controller/goog_cc/send_side_bandwidth_estimation.h"
#include "modules/congestion_controller/rtp/transport_feedback_adapter.h"
#include "modules/remote_bitrate_estimator/include/remote_bitrate_estimator.h"
#include "modules/remote_bitrate_estimator/remote_bitrate_estimator_abs_send_time.h"
#include "modules/remote_bitrate_estimator/remote_bitrate_estimator_single_stream.h"
#include "modules/rtp_rtcp/include/recovered_packet_receiver.h"
#include "modules/rtp_rtcp/include/rtp_header_extension_map.h"
#include "modules/rtp_rtcp/source/rtcp_packet/transport_feedback.h"
#include "modules/rtp_rtcp/source/rtp_header_extensions.h"
#include "modules/rtp_rtcp/source/rtp_packet_received.h"
#include "modules/rtp_rtcp/source/rtp_packet_to_send.h"
#include "modules/rtp_rtcp/source/ulpfec_receiver.h"
#include "rtc_base/network/sent_packet.h"
#include "system_wrappers/include/clock.h"

namespace licode_m159 {
namespace {

class RecoveredBridge : public webrtc::RecoveredPacketReceiver {
 public:
  RecoveredBridge(void* ctx, RecoveredFn callback) : ctx_(ctx), callback_(callback) {}
  void OnRecoveredPacket(const webrtc::RtpPacketReceived& packet) override {
    if (callback_) {
      callback_(ctx_, packet.data(), packet.size());
    }
  }

 private:
  void* ctx_;
  RecoveredFn callback_;
};

class BitrateBridge : public webrtc::RemoteBitrateObserver {
 public:
  BitrateBridge(void* ctx, BitrateFn callback) : ctx_(ctx), callback_(callback) {}
  void OnReceiveBitrateChanged(const std::vector<uint32_t>& ssrcs, uint32_t bitrate) override {
    if (callback_) {
      callback_(ctx_, ssrcs.data(), ssrcs.size(), bitrate);
    }
  }

 private:
  void* ctx_;
  BitrateFn callback_;
};

struct UlpfecHolder {
  std::unique_ptr<RecoveredBridge> callback;
  std::unique_ptr<webrtc::UlpfecReceiver> receiver;
};

struct RbeHolder {
  explicit RbeHolder(webrtc::Environment environment) : env(std::move(environment)) {}

  webrtc::Environment env;
  std::unique_ptr<BitrateBridge> observer;
  std::unique_ptr<webrtc::RemoteBitrateEstimator> estimator;
  webrtc::RemoteBitrateEstimatorAbsSendTime* abs = nullptr;
  webrtc::RemoteBitrateEstimatorSingleStream* single = nullptr;
  webrtc::RtpHeaderExtensionMap extensions;
  bool abs_send_time = false;
};

struct SendSideHolder {
  std::unique_ptr<webrtc::FieldTrials> trials;
  webrtc::RtcEventLogNull event_log;
  std::unique_ptr<webrtc::SendSideBandwidthEstimation> bwe;
};

struct AckHolder {
  std::unique_ptr<webrtc::FieldTrials> trials;
  std::unique_ptr<webrtc::AcknowledgedBitrateEstimatorInterface> estimator;
};

struct TwccHolder {
  webrtc::TransportFeedbackAdapter adapter;
  webrtc::RtpHeaderExtensionMap extensions;
  std::optional<webrtc::TransportPacketsFeedback> last_report;
};

webrtc::FieldTrials* AsTrials(void* ptr) {
  return static_cast<webrtc::FieldTrials*>(ptr);
}

}  // namespace

void* ClockRealtime() {
  return webrtc::Clock::GetRealTimeClock();
}

int64_t ClockNowMs(void* clock) {
  return static_cast<webrtc::Clock*>(clock)->TimeInMilliseconds();
}

void* FieldTrialsCreate(const std::string& trials) {
  return new webrtc::FieldTrials(trials, false);
}

void FieldTrialsDestroy(void* trials) {
  delete AsTrials(trials);
}

std::string FieldTrialsLookup(void* trials, const std::string& key) {
  return AsTrials(trials)->Lookup(key);
}

void* UlpfecCreate(uint32_t ssrc, int payload_type, void* /*clock*/, void* ctx, RecoveredFn callback) {
  auto holder = std::make_unique<UlpfecHolder>();
  holder->callback = std::make_unique<RecoveredBridge>(ctx, callback);
  holder->receiver = std::make_unique<webrtc::UlpfecReceiver>(
      ssrc, payload_type, holder->callback.get(), webrtc::Clock::GetRealTimeClock());
  return holder.release();
}

void UlpfecDestroy(void* fec) {
  delete static_cast<UlpfecHolder*>(fec);
}

bool UlpfecAddRed(void* fec, const uint8_t* packet, size_t length) {
  auto* holder = static_cast<UlpfecHolder*>(fec);
  webrtc::RtpPacketReceived parsed;
  if (!parsed.Parse(packet, length)) {
    return false;
  }
  return holder->receiver->AddReceivedRedPacket(parsed);
}

void UlpfecProcess(void* fec) {
  static_cast<UlpfecHolder*>(fec)->receiver->ProcessReceivedFec();
}

void* RbeCreate(bool abs_send_time, void* /*clock*/, void* ctx, BitrateFn callback) {
  webrtc::EnvironmentFactory factory;
  factory.Set(webrtc::Clock::GetRealTimeClock());
  auto holder = std::make_unique<RbeHolder>(factory.Create());
  holder->observer = std::make_unique<BitrateBridge>(ctx, callback);
  holder->abs_send_time = abs_send_time;
  holder->extensions.RegisterByType(webrtc::RtpHeaderExtensionId(1),
                                    webrtc::kRtpExtensionAbsoluteSendTime);
  holder->extensions.RegisterByType(webrtc::RtpHeaderExtensionId(2),
                                    webrtc::kRtpExtensionTransmissionTimeOffset);
  if (abs_send_time) {
    auto estimator = std::make_unique<webrtc::RemoteBitrateEstimatorAbsSendTime>(
        holder->env, holder->observer.get());
    holder->abs = estimator.get();
    holder->estimator = std::move(estimator);
  } else {
    auto estimator = std::make_unique<webrtc::RemoteBitrateEstimatorSingleStream>(
        holder->env, holder->observer.get());
    holder->single = estimator.get();
    holder->estimator = std::move(estimator);
  }
  return holder.release();
}

void RbeDestroy(void* rbe) {
  delete static_cast<RbeHolder*>(rbe);
}

void RbeIncomingPacket(void* rbe, int64_t arrival_time_ms, const uint8_t* packet, size_t length,
                       const int* /*extension_ids*/, size_t /*extension_id_count*/) {
  auto* holder = static_cast<RbeHolder*>(rbe);
  webrtc::RtpPacketReceived parsed(&holder->extensions, webrtc::Timestamp::Millis(arrival_time_ms));
  if (!parsed.Parse(packet, length)) {
    webrtc::RtpPacketReceived fallback(&holder->extensions, webrtc::Timestamp::Millis(arrival_time_ms));
    fallback.SetSsrc(0);
    holder->estimator->IncomingPacket(fallback);
    return;
  }
  parsed.set_arrival_time(webrtc::Timestamp::Millis(arrival_time_ms));
  holder->estimator->IncomingPacket(parsed);
}

int64_t RbeProcess(void* rbe) {
  return static_cast<RbeHolder*>(rbe)->estimator->Process().ms();
}

void RbeOnRttUpdate(void* rbe, int64_t avg_rtt_ms, int64_t max_rtt_ms) {
  auto* holder = static_cast<RbeHolder*>(rbe);
  if (holder->abs) {
    holder->abs->OnRttUpdate(avg_rtt_ms, max_rtt_ms);
  } else if (holder->single) {
    holder->single->OnRttUpdate(avg_rtt_ms, max_rtt_ms);
  }
}

void RbeRemoveStream(void* rbe, uint32_t ssrc) {
  static_cast<RbeHolder*>(rbe)->estimator->RemoveStream(ssrc);
}

bool RbeLatestEstimate(void* rbe, uint32_t* bitrate_bps) {
  webrtc::DataRate estimate = static_cast<RbeHolder*>(rbe)->estimator->LatestEstimate();
  if (estimate.IsZero()) {
    return false;
  }
  *bitrate_bps = static_cast<uint32_t>(estimate.bps());
  return true;
}

void* SendSideCreate(const std::string& trials) {
  auto holder = std::make_unique<SendSideHolder>();
  holder->trials = std::make_unique<webrtc::FieldTrials>(trials, false);
  holder->bwe = std::make_unique<webrtc::SendSideBandwidthEstimation>(holder->trials.get(),
                                                                     &holder->event_log);
  return holder.release();
}

void SendSideDestroy(void* bwe) {
  delete static_cast<SendSideHolder*>(bwe);
}

int64_t SendSideTargetRateBps(void* bwe) {
  return static_cast<SendSideHolder*>(bwe)->bwe->target_rate().bps();
}

void SendSideUpdateEstimate(void* bwe, int64_t at_time_ms) {
  static_cast<SendSideHolder*>(bwe)->bwe->UpdateEstimate(webrtc::Timestamp::Millis(at_time_ms));
}

void SendSideOnSentPacket(void* bwe, int64_t send_time_ms, int64_t size_bytes, int64_t sequence_number) {
  webrtc::SentPacket packet;
  packet.send_time = webrtc::Timestamp::Millis(send_time_ms);
  packet.size = webrtc::DataSize::Bytes(size_bytes);
  packet.sequence_number = sequence_number;
  static_cast<SendSideHolder*>(bwe)->bwe->OnSentPacket(packet);
}

void SendSideUpdateReceiverEstimate(void* bwe, int64_t at_time_ms, int64_t bandwidth_bps) {
  static_cast<SendSideHolder*>(bwe)->bwe->UpdateReceiverEstimate(
      webrtc::Timestamp::Millis(at_time_ms), webrtc::DataRate::BitsPerSec(bandwidth_bps));
}

void SendSideUpdatePacketsLost(void* bwe, int64_t packets_lost, int64_t packets, int64_t at_time_ms) {
  static_cast<SendSideHolder*>(bwe)->bwe->UpdatePacketsLost(
      packets_lost, packets, webrtc::Timestamp::Millis(at_time_ms));
}

void SendSideUpdateRtt(void* bwe, int64_t rtt_ms, int64_t at_time_ms) {
  static_cast<SendSideHolder*>(bwe)->bwe->UpdateRtt(
      webrtc::TimeDelta::Millis(rtt_ms), webrtc::Timestamp::Millis(at_time_ms));
}

void SendSideSetBitrates(void* bwe, bool has_send, int64_t send_bps, int64_t min_bps, int64_t max_bps,
                         int64_t at_time_ms) {
  std::optional<webrtc::DataRate> send;
  if (has_send) {
    send = webrtc::DataRate::BitsPerSec(send_bps);
  }
  static_cast<SendSideHolder*>(bwe)->bwe->SetBitrates(
      send, webrtc::DataRate::BitsPerSec(min_bps), webrtc::DataRate::BitsPerSec(max_bps),
      webrtc::Timestamp::Millis(at_time_ms));
}

void SendSideSetAcknowledgedRate(void* bwe, bool has_rate, int64_t rate_bps, int64_t at_time_ms) {
  std::optional<webrtc::DataRate> rate;
  if (has_rate) {
    rate = webrtc::DataRate::BitsPerSec(rate_bps);
  }
  static_cast<SendSideHolder*>(bwe)->bwe->SetAcknowledgedRate(
      rate, webrtc::Timestamp::Millis(at_time_ms));
}

namespace {

webrtc::PacketResult ToM159Packet(const PacketFeedback& packet) {
  webrtc::PacketResult result;
  result.sent_packet.send_time = webrtc::Timestamp::Millis(packet.send_time_ms);
  result.sent_packet.size = webrtc::DataSize::Bytes(packet.size_bytes);
  result.sent_packet.sequence_number = packet.sequence_number;
  result.receive_time = packet.received ? webrtc::Timestamp::Millis(packet.receive_time_ms)
                                        : webrtc::Timestamp::PlusInfinity();
  return result;
}

PacketFeedback FromM159Packet(const webrtc::PacketResult& packet) {
  PacketFeedback out;
  out.send_time_ms = packet.sent_packet.send_time.ms();
  out.size_bytes = packet.sent_packet.size.bytes();
  out.sequence_number = packet.sent_packet.sequence_number;
  out.received = packet.IsReceived();
  out.receive_time_ms = out.received ? packet.receive_time.ms() : 0;
  return out;
}

}  // namespace

void SendSideOnTransportFeedback(void* bwe, const PacketFeedback* packets, size_t count,
                                 int64_t feedback_time_ms) {
  webrtc::TransportPacketsFeedback feedback;
  feedback.feedback_time = webrtc::Timestamp::Millis(feedback_time_ms);
  feedback.packet_feedbacks.reserve(count);
  for (size_t i = 0; i < count; ++i) {
    feedback.packet_feedbacks.push_back(ToM159Packet(packets[i]));
  }
  static_cast<SendSideHolder*>(bwe)->bwe->UpdateLossBasedEstimator(
      feedback, webrtc::BandwidthUsage::kBwNormal, std::nullopt, false);
}

void* AckCreate(const std::string& trials) {
  auto holder = std::make_unique<AckHolder>();
  holder->trials = std::make_unique<webrtc::FieldTrials>(trials, false);
  holder->estimator = webrtc::AcknowledgedBitrateEstimatorInterface::Create(holder->trials.get());
  return holder.release();
}

void AckDestroy(void* ack) {
  delete static_cast<AckHolder*>(ack);
}

void AckIncoming(void* ack, const PacketFeedback* packets, size_t count) {
  std::vector<webrtc::PacketResult> converted;
  converted.reserve(count);
  for (size_t i = 0; i < count; ++i) {
    converted.push_back(ToM159Packet(packets[i]));
  }
  static_cast<AckHolder*>(ack)->estimator->IncomingPacketFeedbackVector(converted);
}

bool AckBitrate(void* ack, int64_t* bps) {
  auto rate = static_cast<AckHolder*>(ack)->estimator->bitrate();
  if (!rate) {
    return false;
  }
  *bps = rate->bps();
  return true;
}

bool AckPeekRate(void* ack, int64_t* bps) {
  auto rate = static_cast<AckHolder*>(ack)->estimator->PeekRate();
  if (!rate) {
    return false;
  }
  *bps = rate->bps();
  return true;
}

void* TwccCreate() {
  auto holder = std::make_unique<TwccHolder>();
  holder->extensions.RegisterByType(webrtc::RtpHeaderExtensionId(3),
                                    webrtc::kRtpExtensionTransportSequenceNumber);
  return holder.release();
}

void TwccDestroy(void* twcc) {
  delete static_cast<TwccHolder*>(twcc);
}

void TwccAddPacket(void* twcc, uint32_t ssrc, uint16_t rtp_sequence, int64_t transport_seq,
                   size_t length, int64_t creation_time_ms) {
  auto* holder = static_cast<TwccHolder*>(twcc);
  webrtc::RtpPacketToSend packet(&holder->extensions);
  packet.SetSsrc(ssrc);
  packet.SetSequenceNumber(rtp_sequence);
  packet.SetPayloadType(96);
  packet.SetPayloadSize(length > 12 ? length - 12 : 0);
  packet.set_transport_sequence_number(transport_seq);
  holder->adapter.AddPacket(packet, webrtc::PacedPacketInfo(), 0,
                            webrtc::Timestamp::Millis(creation_time_ms));
}

bool TwccProcessSent(void* twcc, int64_t packet_id, int64_t send_time_ms, size_t packet_size,
                     int64_t* out_send_time_ms, int64_t* out_size_bytes, int64_t* out_sequence) {
  webrtc::SentPacketInfo info(packet_id, send_time_ms);
  info.info.packet_size_bytes = packet_size;
  auto processed = static_cast<TwccHolder*>(twcc)->adapter.ProcessSentPacket(info);
  if (!processed) {
    return false;
  }
  *out_send_time_ms = processed->send_time.ms();
  *out_size_bytes = processed->size.bytes();
  *out_sequence = processed->sequence_number;
  return true;
}

void* TwccProcessFeedback(void* twcc, const uint8_t* rtcp, size_t length, int64_t receive_time_ms) {
  auto* holder = static_cast<TwccHolder*>(twcc);
  auto feedback = webrtc::rtcp::TransportFeedback::ParseFrom(rtcp, length);
  if (!feedback) {
    holder->last_report.reset();
    return nullptr;
  }
  holder->last_report = holder->adapter.ProcessTransportFeedback(
      *feedback, webrtc::Timestamp::Millis(receive_time_ms));
  if (!holder->last_report) {
    return nullptr;
  }
  return &holder->last_report.value();
}

int64_t TwccFeedbackTimeMs(void* report) {
  return static_cast<webrtc::TransportPacketsFeedback*>(report)->feedback_time.ms();
}

size_t TwccFeedbackPacketCount(void* report) {
  return static_cast<webrtc::TransportPacketsFeedback*>(report)->packet_feedbacks.size();
}

bool TwccFeedbackPacket(void* report, size_t index, PacketFeedback* out) {
  const auto& packets = static_cast<webrtc::TransportPacketsFeedback*>(report)->packet_feedbacks;
  if (!out || index >= packets.size()) {
    return false;
  }
  *out = FromM159Packet(packets[index]);
  return true;
}

}  // namespace licode_m159
