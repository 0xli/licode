#include "webrtc/modules/congestion_controller/goog_cc/acknowledged_bitrate_estimator_interface.h"
#include "webrtc/modules/congestion_controller/goog_cc/send_side_bandwidth_estimation.h"
#include "webrtc/modules/congestion_controller/rtp/transport_feedback_adapter.h"
#include "webrtc/modules/remote_bitrate_estimator/remote_bitrate_estimator_abs_send_time.h"
#include "webrtc/modules/remote_bitrate_estimator/remote_bitrate_estimator_single_stream.h"
#include "webrtc/modules/rtp_rtcp/include/ulpfec_receiver.h"
#include "webrtc/modules/rtp_rtcp/source/rtcp_packet/transport_feedback.h"
#include "webrtc/system_wrappers/include/clock.h"
#include "webrtc/test/explicit_key_value_config.h"
#include "webrtc_adapter/m159_bridge.h"

#include <algorithm>
#include <utility>
#include <vector>

namespace webrtc {
namespace {

std::string TrialsFromConfig(const void* key_value_config) {
  if (!key_value_config) {
    return "WebRTC-Bwe-LossBasedControl/Enabled:true/";
  }
  return static_cast<const test::ExplicitKeyValueConfig*>(key_value_config)->trials();
}

class UlpfecReceiverAdapter : public UlpfecReceiver {
 public:
  UlpfecReceiverAdapter(uint32_t ssrc, RecoveredPacketReceiver* callback)
      : fec_(licode_m159::UlpfecCreate(
            ssrc, 117, licode_m159::ClockRealtime(), callback,
            [](void* ctx, const uint8_t* packet, size_t length) {
              static_cast<RecoveredPacketReceiver*>(ctx)->OnRecoveredPacket(packet, length);
            })) {}

  ~UlpfecReceiverAdapter() override { licode_m159::UlpfecDestroy(fec_); }

  bool AddReceivedRedPacket(const RtpPacketReceived& rtp_packet,
                            uint8_t /*ulpfec_payload_type*/) override {
    // Erizo checks == 0, so report success as 0/false.
    return !licode_m159::UlpfecAddRed(fec_, rtp_packet.data(), rtp_packet.size());
  }

  int32_t ProcessReceivedFec() override {
    licode_m159::UlpfecProcess(fec_);
    return 0;
  }

  FecPacketCounter GetPacketCounter() const override { return {}; }

  void SetRtpExtensions(rtc::ArrayView<const RtpExtension> /*extensions*/) override {}

 private:
  void* fec_;
};

class RbeAdapterBase {
 public:
  RbeAdapterBase(bool abs_send_time, RemoteBitrateObserver* observer, Clock* clock)
      : rbe_(licode_m159::RbeCreate(
            abs_send_time, clock, observer,
            [](void* ctx, const uint32_t* ssrcs, size_t ssrc_count, uint32_t bitrate) {
              std::vector<uint32_t> ssrc_vec(ssrcs, ssrcs + ssrc_count);
              static_cast<RemoteBitrateObserver*>(ctx)->OnReceiveBitrateChanged(ssrc_vec, bitrate);
            })),
        last_process_ms_(500) {}

  ~RbeAdapterBase() { licode_m159::RbeDestroy(rbe_); }

  void IncomingPacket(int64_t arrival_time_ms, size_t payload_size, const RTPHeader& header) {
    uint8_t packet[1500] = {0};
    packet[0] = 0x80;
    packet[1] = header.payloadType;
    packet[2] = static_cast<uint8_t>(header.sequenceNumber >> 8);
    packet[3] = static_cast<uint8_t>(header.sequenceNumber);
    packet[4] = static_cast<uint8_t>(header.timestamp >> 24);
    packet[5] = static_cast<uint8_t>(header.timestamp >> 16);
    packet[6] = static_cast<uint8_t>(header.timestamp >> 8);
    packet[7] = static_cast<uint8_t>(header.timestamp);
    packet[8] = static_cast<uint8_t>(header.ssrc >> 24);
    packet[9] = static_cast<uint8_t>(header.ssrc >> 16);
    packet[10] = static_cast<uint8_t>(header.ssrc >> 8);
    packet[11] = static_cast<uint8_t>(header.ssrc);
    size_t length = 12;
    if (header.extension.hasAbsoluteSendTime) {
      packet[0] |= 0x10;
      packet[12] = 0xBE;
      packet[13] = 0xDE;
      packet[14] = 0x00;
      packet[15] = 0x01;
      packet[16] = 0x12;
      packet[17] = static_cast<uint8_t>(header.extension.absoluteSendTime >> 16);
      packet[18] = static_cast<uint8_t>(header.extension.absoluteSendTime >> 8);
      packet[19] = static_cast<uint8_t>(header.extension.absoluteSendTime);
      length = 20;
    }
    if (payload_size > 0 && length + payload_size < sizeof(packet)) {
      length += payload_size;
    }
    licode_m159::RbeIncomingPacket(rbe_, arrival_time_ms, packet, length, nullptr, 0);
  }

  void Process() { last_process_ms_ = licode_m159::RbeProcess(rbe_); }
  int64_t TimeUntilNextProcess() const { return last_process_ms_ > 0 ? last_process_ms_ : 500; }
  void OnRttUpdate(int64_t avg_rtt_ms, int64_t max_rtt_ms) {
    licode_m159::RbeOnRttUpdate(rbe_, avg_rtt_ms, max_rtt_ms);
  }
  void RemoveStream(uint32_t ssrc) { licode_m159::RbeRemoveStream(rbe_, ssrc); }
  bool LatestEstimate(std::vector<uint32_t>* ssrcs, uint32_t* bitrate_bps) const {
    if (ssrcs) {
      ssrcs->clear();
    }
    return licode_m159::RbeLatestEstimate(rbe_, bitrate_bps);
  }

 private:
  void* rbe_;
  int64_t last_process_ms_;
};

class AckAdapter : public AcknowledgedBitrateEstimatorInterface {
 public:
  explicit AckAdapter(const void* key_value_config)
      : ack_(licode_m159::AckCreate(TrialsFromConfig(key_value_config))) {}
  ~AckAdapter() override { licode_m159::AckDestroy(ack_); }

  void IncomingPacketFeedbackVector(const std::vector<PacketResult>& packet_feedback_vector) override {
    std::vector<licode_m159::PacketFeedback> converted;
    converted.reserve(packet_feedback_vector.size());
    for (const auto& packet : packet_feedback_vector) {
      licode_m159::PacketFeedback out;
      out.send_time_ms = packet.sent_packet.send_time.ms();
      out.size_bytes = packet.sent_packet.size.bytes();
      out.sequence_number = packet.sent_packet.sequence_number;
      out.received = packet.IsReceived();
      out.receive_time_ms = out.received ? packet.receive_time.ms() : 0;
      converted.push_back(out);
    }
    licode_m159::AckIncoming(ack_, converted.data(), converted.size());
  }
  absl::optional<DataRate> bitrate() const override {
    int64_t bps = 0;
    if (!licode_m159::AckBitrate(ack_, &bps)) {
      return absl::nullopt;
    }
    return DataRate::BitsPerSec(bps);
  }
  absl::optional<DataRate> PeekRate() const override {
    int64_t bps = 0;
    if (!licode_m159::AckPeekRate(ack_, &bps)) {
      return absl::nullopt;
    }
    return DataRate::BitsPerSec(bps);
  }

 private:
  void* ack_;
};

}  // namespace

class RemoteBitrateEstimatorAbsSendTime::Impl {
 public:
  std::unique_ptr<RbeAdapterBase> base;
};

class RemoteBitrateEstimatorSingleStream::Impl {
 public:
  std::unique_ptr<RbeAdapterBase> base;
};

class SendSideBandwidthEstimation::Impl {
 public:
  explicit Impl(const void* key_value_config)
      : bwe_(licode_m159::SendSideCreate(TrialsFromConfig(key_value_config))) {}
  ~Impl() { licode_m159::SendSideDestroy(bwe_); }
  void* bwe_;
};

class TransportFeedbackAdapter::Impl {
 public:
  Impl() : twcc_(licode_m159::TwccCreate()) {}
  ~Impl() { licode_m159::TwccDestroy(twcc_); }
  void* twcc_;
};

class test::ExplicitKeyValueConfig::Impl {
 public:
  explicit Impl(const std::string& trials)
      : trials_(trials), field_trials_(licode_m159::FieldTrialsCreate(trials)) {}
  ~Impl() { licode_m159::FieldTrialsDestroy(field_trials_); }
  std::string trials_;
  void* field_trials_;
};

std::unique_ptr<UlpfecReceiver> UlpfecReceiver::Create(
    uint32_t ssrc,
    RecoveredPacketReceiver* callback,
    rtc::ArrayView<const RtpExtension> /*extensions*/) {
  return std::make_unique<UlpfecReceiverAdapter>(ssrc, callback);
}

RemoteBitrateEstimatorAbsSendTime::RemoteBitrateEstimatorAbsSendTime(
    RemoteBitrateObserver* observer, Clock* clock)
    : impl_(std::make_unique<Impl>()) {
  impl_->base = std::make_unique<RbeAdapterBase>(true, observer, clock);
}
RemoteBitrateEstimatorAbsSendTime::~RemoteBitrateEstimatorAbsSendTime() = default;
void RemoteBitrateEstimatorAbsSendTime::IncomingPacket(int64_t arrival_time_ms, size_t payload_size,
                                                       const RTPHeader& header) {
  impl_->base->IncomingPacket(arrival_time_ms, payload_size, header);
}
void RemoteBitrateEstimatorAbsSendTime::Process() { impl_->base->Process(); }
int64_t RemoteBitrateEstimatorAbsSendTime::TimeUntilNextProcess() {
  return impl_->base->TimeUntilNextProcess();
}
void RemoteBitrateEstimatorAbsSendTime::OnRttUpdate(int64_t avg_rtt_ms, int64_t max_rtt_ms) {
  impl_->base->OnRttUpdate(avg_rtt_ms, max_rtt_ms);
}
void RemoteBitrateEstimatorAbsSendTime::RemoveStream(uint32_t ssrc) { impl_->base->RemoveStream(ssrc); }
bool RemoteBitrateEstimatorAbsSendTime::LatestEstimate(std::vector<uint32_t>* ssrcs,
                                                       uint32_t* bitrate_bps) const {
  return impl_->base->LatestEstimate(ssrcs, bitrate_bps);
}
void RemoteBitrateEstimatorAbsSendTime::SetMinBitrate(int /*min_bitrate_bps*/) {}

RemoteBitrateEstimatorSingleStream::RemoteBitrateEstimatorSingleStream(
    RemoteBitrateObserver* observer, Clock* clock)
    : impl_(std::make_unique<Impl>()) {
  impl_->base = std::make_unique<RbeAdapterBase>(false, observer, clock);
}
RemoteBitrateEstimatorSingleStream::~RemoteBitrateEstimatorSingleStream() = default;
void RemoteBitrateEstimatorSingleStream::IncomingPacket(int64_t arrival_time_ms, size_t payload_size,
                                                        const RTPHeader& header) {
  impl_->base->IncomingPacket(arrival_time_ms, payload_size, header);
}
void RemoteBitrateEstimatorSingleStream::Process() { impl_->base->Process(); }
int64_t RemoteBitrateEstimatorSingleStream::TimeUntilNextProcess() {
  return impl_->base->TimeUntilNextProcess();
}
void RemoteBitrateEstimatorSingleStream::OnRttUpdate(int64_t avg_rtt_ms, int64_t max_rtt_ms) {
  impl_->base->OnRttUpdate(avg_rtt_ms, max_rtt_ms);
}
void RemoteBitrateEstimatorSingleStream::RemoveStream(uint32_t ssrc) { impl_->base->RemoveStream(ssrc); }
bool RemoteBitrateEstimatorSingleStream::LatestEstimate(std::vector<uint32_t>* ssrcs,
                                                        uint32_t* bitrate_bps) const {
  return impl_->base->LatestEstimate(ssrcs, bitrate_bps);
}
void RemoteBitrateEstimatorSingleStream::SetMinBitrate(int /*min_bitrate_bps*/) {}

SendSideBandwidthEstimation::SendSideBandwidthEstimation(const void* key_value_config)
    : impl_(std::make_unique<Impl>(key_value_config)) {}
SendSideBandwidthEstimation::~SendSideBandwidthEstimation() = default;
DataRate SendSideBandwidthEstimation::target_rate() const {
  return DataRate::BitsPerSec(licode_m159::SendSideTargetRateBps(impl_->bwe_));
}
DataRate SendSideBandwidthEstimation::GetEstimatedLinkCapacity() const {
  return target_rate();
}
void SendSideBandwidthEstimation::UpdateEstimate(Timestamp at_time) {
  licode_m159::SendSideUpdateEstimate(impl_->bwe_, at_time.ms());
}
void SendSideBandwidthEstimation::OnSentPacket(const SentPacket& sent_packet) {
  licode_m159::SendSideOnSentPacket(impl_->bwe_, sent_packet.send_time.ms(),
                                    sent_packet.size.bytes(), sent_packet.sequence_number);
}
void SendSideBandwidthEstimation::UpdateReceiverEstimate(Timestamp at_time, DataRate bandwidth) {
  licode_m159::SendSideUpdateReceiverEstimate(impl_->bwe_, at_time.ms(), bandwidth.bps());
}
void SendSideBandwidthEstimation::UpdatePacketsLost(int64_t packets_lost, int64_t number_of_packets,
                                                    Timestamp at_time) {
  licode_m159::SendSideUpdatePacketsLost(impl_->bwe_, packets_lost, number_of_packets, at_time.ms());
}
void SendSideBandwidthEstimation::UpdateRtt(TimeDelta rtt, Timestamp at_time) {
  licode_m159::SendSideUpdateRtt(impl_->bwe_, rtt.ms(), at_time.ms());
}
void SendSideBandwidthEstimation::SetBitrates(absl::optional<DataRate> send_bitrate,
                                              DataRate min_bitrate,
                                              DataRate max_bitrate,
                                              Timestamp at_time) {
  licode_m159::SendSideSetBitrates(impl_->bwe_, send_bitrate.has_value(),
                                   send_bitrate ? send_bitrate->bps() : 0,
                                   min_bitrate.bps(), max_bitrate.bps(), at_time.ms());
}
void SendSideBandwidthEstimation::SetAcknowledgedRate(absl::optional<DataRate> acknowledged_rate,
                                                      Timestamp at_time) {
  licode_m159::SendSideSetAcknowledgedRate(impl_->bwe_, acknowledged_rate.has_value(),
                                           acknowledged_rate ? acknowledged_rate->bps() : 0,
                                           at_time.ms());
}
void SendSideBandwidthEstimation::IncomingPacketFeedbackVector(const TransportPacketsFeedback& report) {
  std::vector<licode_m159::PacketFeedback> converted;
  converted.reserve(report.packet_feedbacks.size());
  for (const auto& packet : report.packet_feedbacks) {
    licode_m159::PacketFeedback out;
    out.send_time_ms = packet.sent_packet.send_time.ms();
    out.size_bytes = packet.sent_packet.size.bytes();
    out.sequence_number = packet.sent_packet.sequence_number;
    out.received = packet.IsReceived();
    out.receive_time_ms = out.received ? packet.receive_time.ms() : 0;
    converted.push_back(out);
  }
  licode_m159::SendSideOnTransportFeedback(impl_->bwe_, converted.data(), converted.size(),
                                           report.feedback_time.ms());
}

std::unique_ptr<AcknowledgedBitrateEstimatorInterface>
AcknowledgedBitrateEstimatorInterface::Create(const void* key_value_config) {
  return std::make_unique<AckAdapter>(key_value_config);
}

TransportFeedbackAdapter::TransportFeedbackAdapter() : impl_(std::make_unique<Impl>()) {}
TransportFeedbackAdapter::~TransportFeedbackAdapter() = default;

void TransportFeedbackAdapter::AddPacket(const RtpPacketSendInfo& packet_info,
                                         size_t /*overhead_bytes*/,
                                         Timestamp creation_time) {
  const uint32_t ssrc = packet_info.media_ssrc ? *packet_info.media_ssrc : 0;
  licode_m159::TwccAddPacket(impl_->twcc_, ssrc, packet_info.rtp_sequence_number,
                             packet_info.transport_sequence_number, packet_info.length,
                             creation_time.ms());
}

absl::optional<SentPacket> TransportFeedbackAdapter::ProcessSentPacket(const rtc::SentPacket& sent_packet) {
  int64_t send_time_ms = 0;
  int64_t size_bytes = 0;
  int64_t sequence = 0;
  if (!licode_m159::TwccProcessSent(impl_->twcc_, sent_packet.packet_id, sent_packet.send_time_ms,
                                    sent_packet.info.packet_size_bytes, &send_time_ms, &size_bytes,
                                    &sequence)) {
    return absl::nullopt;
  }
  SentPacket processed;
  processed.send_time = Timestamp::Millis(send_time_ms);
  processed.size = DataSize::Bytes(size_bytes);
  processed.sequence_number = sequence;
  return processed;
}

absl::optional<TransportPacketsFeedback> TransportFeedbackAdapter::ProcessTransportFeedback(
    const rtcp::TransportFeedback& feedback,
    Timestamp feedback_receive_time) {
  webrtc::Buffer raw = feedback.Build();
  void* report = licode_m159::TwccProcessFeedback(impl_->twcc_, raw.data(), raw.size(),
                                                  feedback_receive_time.ms());
  if (!report) {
    return absl::nullopt;
  }
  TransportPacketsFeedback converted;
  converted.feedback_time = Timestamp::Millis(licode_m159::TwccFeedbackTimeMs(report));
  const size_t count = licode_m159::TwccFeedbackPacketCount(report);
  converted.packet_feedbacks.reserve(count);
  for (size_t i = 0; i < count; ++i) {
    licode_m159::PacketFeedback packet;
    if (!licode_m159::TwccFeedbackPacket(report, i, &packet)) {
      continue;
    }
    PacketResult result;
    result.sent_packet.send_time = Timestamp::Millis(packet.send_time_ms);
    result.sent_packet.size = DataSize::Bytes(packet.size_bytes);
    result.sent_packet.sequence_number = packet.sequence_number;
    result.receive_time = packet.received ? Timestamp::Millis(packet.receive_time_ms)
                                          : Timestamp::PlusInfinity();
    converted.packet_feedbacks.push_back(result);
  }
  return converted;
}

namespace test {

ExplicitKeyValueConfig::ExplicitKeyValueConfig(const std::string& s)
    : impl_(std::make_unique<Impl>(s)) {}
ExplicitKeyValueConfig::~ExplicitKeyValueConfig() = default;
std::string ExplicitKeyValueConfig::Lookup(absl::string_view key) const {
  return licode_m159::FieldTrialsLookup(impl_->field_trials_, std::string(key));
}
const FieldTrialsView* ExplicitKeyValueConfig::field_trials() const {
  return nullptr;
}
const std::string& ExplicitKeyValueConfig::trials() const {
  return impl_->trials_;
}

}  // namespace test

std::vector<PacketResult> TransportPacketsFeedback::SortedByReceiveTime() const {
  std::vector<PacketResult> sorted = packet_feedbacks;
  std::sort(sorted.begin(), sorted.end(), [](const PacketResult& lhs, const PacketResult& rhs) {
    return lhs.receive_time.ms() < rhs.receive_time.ms();
  });
  return sorted;
}

namespace {

class RealTimeClock : public Clock {
 public:
  int64_t TimeInMilliseconds() override {
    return licode_m159::ClockNowMs(licode_m159::ClockRealtime());
  }
};

}  // namespace

Clock* Clock::GetRealTimeClock() {
  static RealTimeClock clock;
  return &clock;
}

namespace rtcp {

std::unique_ptr<TransportFeedback> TransportFeedback::ParseFrom(const uint8_t* buffer, size_t length) {
  if (!buffer || length == 0) {
    return nullptr;
  }
  auto feedback = std::make_unique<TransportFeedback>();
  feedback->raw_.assign(buffer, buffer + length);
  return feedback;
}

Buffer TransportFeedback::Build() const {
  Buffer buffer;
  buffer.assign(raw_.data(), raw_.size());
  return buffer;
}

}  // namespace rtcp
}  // namespace webrtc
