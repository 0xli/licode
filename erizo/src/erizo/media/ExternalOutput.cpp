#include "media/ExternalOutput.h"

extern "C" {
#include <libavutil/channel_layout.h>
#include <libavutil/intreadwrite.h>
#include <libavutil/mathematics.h>
}

#include <sys/time.h>

#include <string>
#include <cstring>

#include "webrtc/api/rtp_parameters.h"

#include "lib/ClockUtils.h"

#include "rtp/RtpHeaders.h"
#include "rtp/RtpVP8Parser.h"

#include "rtp/QualityFilterHandler.h"
#include "rtp/LayerBitrateCalculationHandler.h"

using std::memcpy;

namespace erizo {

namespace {
bool inspectH264AnnexB(const uint8_t* data, int size, bool* has_idr, bool* has_param_set) {
  *has_idr = false;
  *has_param_set = false;
  if (!data || size < 5) {
    return false;
  }
  for (int i = 0; i + 4 < size; ++i) {
    if (data[i] == 0x00 && data[i + 1] == 0x00 &&
        data[i + 2] == 0x00 && data[i + 3] == 0x01) {
      uint8_t nal_type = data[i + 4] & 0x1f;
      if (nal_type == 5) {
        *has_idr = true;
      } else if (nal_type == 7 || nal_type == 8) {
        *has_param_set = true;
      }
      i += 3;
    }
  }
  return *has_idr || *has_param_set;
}
}  // namespace

DEFINE_LOGGER(ExternalOutput, "media.ExternalOutput");
ExternalOutput::ExternalOutput(std::shared_ptr<Worker> worker, const std::string& output_url,
                               const std::vector<RtpMap> rtp_mappings,
                               const std::vector<erizo::ExtMap> ext_mappings, bool hasAudio, bool hasVideo)
  : worker_{worker}, pipeline_{Pipeline::create()}, audio_queue_{5.0, 10.0}, video_queue_{5.0, 10.0},
    recording_{false}, inited_{false}, closed_{false}, video_stream_{nullptr},
    audio_stream_{nullptr}, context_{nullptr}, output_url_{output_url}, header_written_{false},
    waiting_for_video_keyframe_{true}, discovered_audio_pt_{-1}, discovered_video_pt_{-1},
    video_source_ssrc_{0},
    first_video_timestamp_{-1}, first_audio_timestamp_{-1},
    first_data_received_{}, video_offset_ms_{-1}, audio_offset_ms_{-1},
    last_video_sequence_number_{0}, last_audio_sequence_number_{0},
    need_to_send_fir_{true}, rtp_mappings_{rtp_mappings}, hasAudio_{hasAudio}, hasVideo_{hasVideo},
    video_codec_{AV_CODEC_ID_NONE}, audio_codec_{AV_CODEC_ID_NONE},
    pipeline_initialized_{false}, ext_processor_{ext_mappings}
     {
  ELOG_DEBUG("Creating output to %s", output_url_.c_str());
  ELOG_DEBUG("Has audio %d has video %d", hasAudio, hasVideo);

  stats_ = std::make_shared<Stats>();
  quality_manager_ = std::make_shared<QualityManager>();

  for (auto rtp_map : rtp_mappings_) {
    switch (rtp_map.media_type) {
      case AUDIO_TYPE:
        audio_maps_[rtp_map.payload_type] = rtp_map;
        break;
      case VIDEO_TYPE:
        video_maps_[rtp_map.payload_type] = rtp_map;
        break;
      case OTHER:
        break;
    }
  }

  int alloc_res = avformat_alloc_output_context2(&context_, nullptr, nullptr, output_url_.c_str());
  if (alloc_res < 0 || context_ == nullptr) {
    char errbuff[256];
    av_strerror(alloc_res, errbuff, sizeof(errbuff));
    ELOG_ERROR("Error allocating output format context for %s: %s", output_url_.c_str(), errbuff);
    context_ = nullptr;
  }

  // Set a fixed extension map to parse video orientation
  // TODO(yannistseng): Update extension maps dymaically from SDP info
  std::shared_ptr<SdpInfo> sdp = std::make_shared<SdpInfo>(rtp_mappings_);
  ExtMap anExt(4, "urn:3gpp:video-orientation");
  anExt.mediaType = VIDEO_TYPE;
  sdp->extMapVector.push_back(anExt);
  ext_processor_.setSdpInfo(sdp);
}

bool ExternalOutput::init() {
  sink_fb_source_ = std::dynamic_pointer_cast<FeedbackSource>(shared_from_this());
  MediaInfo m;
  m.hasVideo = false;
  m.hasAudio = false;
  recording_ = true;
  closed_ = false;
  asyncTask([] (std::shared_ptr<ExternalOutput> output) {
    output->initializePipeline();
  });
  thread_ = boost::thread(&ExternalOutput::sendLoop, this);
  ELOG_DEBUG("Initialized successfully");
  return true;
}

ExternalOutput::~ExternalOutput() {
  ELOG_DEBUG("Destructing");
  if (recording_) {
    syncClose();
  } else if (context_ != nullptr) {
    if (!(context_->oformat && (context_->oformat->flags & AVFMT_NOFILE))) {
      avio_closep(&context_->pb);
    }
    avformat_free_context(context_);
    context_ = nullptr;
  }
}

boost::future<void> ExternalOutput::close() {
  std::shared_ptr<ExternalOutput> shared_this = shared_from_this();
  return asyncTask([shared_this] (std::shared_ptr<ExternalOutput> connection) {
    shared_this->syncClose();
  });
}

void ExternalOutput::syncClose() {
  if (!recording_) {
    return;
  }
  recording_ = false;
  // Stop our thread so we can safely flush and close our FFmpeg output context.
  cond_.notify_one();
  if (thread_.joinable()) {
    thread_.join();
  }

  if (context_ != nullptr && header_written_) {
    av_interleaved_write_frame(context_, nullptr);
    av_write_trailer(context_);
    header_written_ = false;
  }

  if (context_ != nullptr) {
    if (!(context_->oformat && (context_->oformat->flags & AVFMT_NOFILE))) {
      avio_closep(&context_->pb);
    }
    avformat_free_context(context_);
    context_ = nullptr;
  }

  video_stream_ = nullptr;
  audio_stream_ = nullptr;
  pipeline_initialized_ = false;
  closed_ = true;

  ELOG_DEBUG("Closed Successfully");
}
boost::future<void> ExternalOutput::asyncTask(
    std::function<void(std::shared_ptr<ExternalOutput>)> f) {
  auto task_promise = std::make_shared<boost::promise<void>>();
  std::weak_ptr<ExternalOutput> weak_this = shared_from_this();
  worker_->task([weak_this, f, task_promise] {
    if (auto this_ptr = weak_this.lock()) {
      f(this_ptr);
    }
    task_promise->set_value();
  });
  return task_promise->get_future();
}

void ExternalOutput::receiveRawData(const RawDataPacket& /*packet*/) {
  return;
}
// This is called by our fec_ object once it recovers a packet.
void ExternalOutput::OnRecoveredPacket(const uint8_t* rtp_packet, size_t rtp_packet_length) {
  if (rtp_packet != nullptr && rtp_packet_length >= RtpHeader::MIN_SIZE &&
      discovered_video_pt_.load(std::memory_order_relaxed) == -1) {
    const RtpHeader* h = reinterpret_cast<const RtpHeader*>(rtp_packet);
    uint8_t pt = h->getPayloadType();
    if (video_maps_.find(pt) != video_maps_.end()) {
      discovered_video_pt_.store(pt, std::memory_order_release);
    }
  }
  video_queue_.pushPacket((const char*)rtp_packet, rtp_packet_length);
}

void ExternalOutput::ensureCodecsDiscovered() {
  if (hasVideo_ && video_codec_ == AV_CODEC_ID_NONE) {
    int pt = discovered_video_pt_.load(std::memory_order_acquire);
    if (pt >= 0) {
      auto it = video_maps_.find(static_cast<uint>(pt));
      if (it != video_maps_.end()) {
        updateVideoCodec(it->second);
      }
    }
  }
  if (hasAudio_ && audio_codec_ == AV_CODEC_ID_NONE) {
    int pt = discovered_audio_pt_.load(std::memory_order_acquire);
    if (pt >= 0) {
      auto it = audio_maps_.find(static_cast<uint>(pt));
      if (it != audio_maps_.end()) {
        updateAudioCodec(it->second);
      }
    }
  }
}

void ExternalOutput::writeAudioData(char* buf, int len) {
  RtpHeader* head = reinterpret_cast<RtpHeader*>(buf);
  uint16_t current_audio_sequence_number = head->getSeqNumber();
  if (first_audio_timestamp_ != -1 &&
      current_audio_sequence_number != static_cast<uint16_t>(last_audio_sequence_number_ + 1)) {
      // Something screwy.  We should always see sequence numbers incrementing monotonically.
      ELOG_DEBUG("Unexpected audio sequence number; current %d, previous %d",
                  current_audio_sequence_number, last_audio_sequence_number_);
  }

  last_audio_sequence_number_ = current_audio_sequence_number;
  if (first_audio_timestamp_ == -1) {
      first_audio_timestamp_ = head->getTimestamp();
  }

  auto map_iterator = audio_maps_.find(head->getPayloadType());
  if (map_iterator != audio_maps_.end()) {
    updateAudioCodec(map_iterator->second);
  }

  ensureCodecsDiscovered();
  initContext();

  if (!header_written_ || audio_stream_ == nullptr) {
      // not yet.
      return;
  }

  int payload_len = len - head->getHeaderLength();
  if (payload_len <= 0) {
      return;
  }

  int64_t current_timestamp = head->getTimestamp();
  if (current_timestamp - first_audio_timestamp_ < 0) {
      // we wrapped.  add 2^32 to correct this. We only handle a single wrap around
      // since that's 13 hours of recording, minimum.
      current_timestamp += 0x100000000LL;
  }

  int sample_rate = audio_stream_->codecpar->sample_rate > 0
      ? audio_stream_->codecpar->sample_rate
      : (audio_map_.clock_rate > 0 ? static_cast<int>(audio_map_.clock_rate) : 48000);
  int64_t timestamp_to_write = av_rescale_q(
      current_timestamp - first_audio_timestamp_,
      AVRational{1, sample_rate},
      audio_stream_->time_base);
  // Adjust for our start time offset
  if (audio_offset_ms_ > 0) {
    timestamp_to_write += av_rescale_q(
        audio_offset_ms_,
        AVRational{1, 1000},
        audio_stream_->time_base);
  }

  AVPacket* av_packet = av_packet_alloc();
  if (av_packet == nullptr) {
    ELOG_ERROR("Error allocating audio AVPacket");
    return;
  }
  if (av_new_packet(av_packet, payload_len) < 0) {
    ELOG_ERROR("Error allocating audio packet buffer");
    av_packet_free(&av_packet);
    return;
  }
  memcpy(av_packet->data, reinterpret_cast<uint8_t*>(buf) + head->getHeaderLength(), payload_len);
  av_packet->pts = timestamp_to_write;
  av_packet->dts = timestamp_to_write;
  // Audio-only files put this stream at index 0. A hardcoded 1 drops every sample.
  av_packet->stream_index = audio_stream_->index;
  av_interleaved_write_frame(context_, av_packet);
  av_packet_free(&av_packet);
}

void ExternalOutput::writeVideoData(char* buf, int len) {
  RtpHeader* head = reinterpret_cast<RtpHeader*>(buf);

  uint16_t current_video_sequence_number = head->getSeqNumber();
  if (first_video_timestamp_ != -1 &&
      current_video_sequence_number != static_cast<uint16_t>(last_video_sequence_number_ + 1)) {
    // Something screwy.  We should always see sequence numbers incrementing monotonically.
    ELOG_DEBUG("Unexpected video sequence number; current %d, previous %d",
              current_video_sequence_number, last_video_sequence_number_);
    // Restart the depacketizer so it looks for the start of a frame
    if (depacketizer_!= nullptr) {
      depacketizer_->reset();
    }
  }

  last_video_sequence_number_ = current_video_sequence_number;

  if (first_video_timestamp_ == -1) {
    first_video_timestamp_ = head->getTimestamp();
  }
  auto map_iterator = video_maps_.find(head->getPayloadType());
  if (map_iterator != video_maps_.end()) {
    updateVideoCodec(map_iterator->second);
    if (map_iterator->second.encoding_name == "VP8" || map_iterator->second.encoding_name == "H264") {
      maybeWriteVideoPacket(buf, len);
    }
  }
}

void ExternalOutput::updateAudioCodec(RtpMap map) {
  if (audio_codec_ != AV_CODEC_ID_NONE) {
    return;
  }
  audio_map_ = map;
  if (map.encoding_name == "opus") {
    audio_codec_ = AV_CODEC_ID_OPUS;
  } else if (map.encoding_name == "PCMU") {
    audio_codec_ = AV_CODEC_ID_PCM_MULAW;
  }
}

void ExternalOutput::updateVideoCodec(RtpMap map) {
  if (video_codec_ != AV_CODEC_ID_NONE) {
    return;
  }
  video_map_ = map;
  if (map.encoding_name == "VP8") {
    depacketizer_.reset(new Vp8Depacketizer());
    video_codec_ = AV_CODEC_ID_VP8;
  } else if (map.encoding_name == "H264") {
    depacketizer_.reset(new H264Depacketizer());
    video_codec_ = AV_CODEC_ID_H264;
  }
}

void ExternalOutput::maybeWriteVideoPacket(char* buf, int len) {
  RtpHeader* head = reinterpret_cast<RtpHeader*>(buf);
  depacketizer_->fetchPacket((unsigned char*)buf, len);
  bool deliver = depacketizer_->processPacket();

  ensureCodecsDiscovered();
  initContext();
  if (!header_written_ || video_stream_ == nullptr) {
    // could not init our context yet; discard completed frame cleanly so buffer stays in sync.
    if (deliver) {
      depacketizer_->reset();
    }
    return;
  }

  if (deliver) {
    int frame_size = depacketizer_->frameSize();
    unsigned char* frame_data = depacketizer_->frame();
    if (frame_size <= 0 || frame_data == nullptr) {
      depacketizer_->reset();
      return;
    }

    bool is_keyframe = false;
    bool is_h264_param_set = false;
    if (video_codec_ == AV_CODEC_ID_VP8) {
      // RFC 6386 section 9.1: bit 0 of the 3-byte frame tag is 0 for keyframes.
      is_keyframe = ((frame_data[0] & 0x01) == 0);
    } else if (video_codec_ == AV_CODEC_ID_H264) {
      inspectH264AnnexB(frame_data, frame_size, &is_keyframe, &is_h264_param_set);
      if (!is_keyframe) {
        is_keyframe = depacketizer_->isKeyframe();
      }
    } else {
      is_keyframe = depacketizer_->isKeyframe();
    }

    if (waiting_for_video_keyframe_) {
      if (is_keyframe) {
        waiting_for_video_keyframe_ = false;
        if (!hasAudio_) {
          first_video_timestamp_ = head->getTimestamp();
        }
      } else if (!is_h264_param_set) {
        ELOG_DEBUG("Dropping initial video interframe while waiting for keyframe");
        depacketizer_->reset();
        return;
      }
    }

    int64_t current_timestamp = head->getTimestamp();
    if (current_timestamp - first_video_timestamp_ < 0) {
      // we wrapped.  add 2^32 to correct this.
      // We only handle a single wrap around since that's ~13 hours of recording, minimum.
      current_timestamp += 0x100000000LL;
    }

    // All of our video offerings are using a 90khz clock.
    int clock_rate = video_map_.clock_rate > 0 ? static_cast<int>(video_map_.clock_rate) : 90000;
    int64_t timestamp_to_write = av_rescale_q(
        current_timestamp - first_video_timestamp_,
        AVRational{1, clock_rate},
        video_stream_->time_base);

    // Adjust for our start time offset
    if (video_offset_ms_ > 0) {
      timestamp_to_write += av_rescale_q(
          video_offset_ms_,
          AVRational{1, 1000},
          video_stream_->time_base);
    }

    AVPacket* av_packet = av_packet_alloc();
    if (av_packet != nullptr && av_new_packet(av_packet, frame_size) == 0) {
      memcpy(av_packet->data, frame_data, frame_size);
      av_packet->pts = timestamp_to_write;
      av_packet->dts = timestamp_to_write;
      if (is_keyframe) {
        av_packet->flags |= AV_PKT_FLAG_KEY;
      }
      av_packet->stream_index = video_stream_->index;
      av_interleaved_write_frame(context_, av_packet);
    }
    if (av_packet != nullptr) {
      av_packet_free(&av_packet);
    }
    depacketizer_->reset();
  }
}

void ExternalOutput::notifyUpdateToHandlers() {
  asyncTask([] (std::shared_ptr<ExternalOutput> output) {
    output->pipeline_->notifyUpdate();
  });
}

void ExternalOutput::initializePipeline() {
  stats_->getNode()["total"].insertStat("senderBitrateEstimation",
      CumulativeStat{static_cast<uint64_t>(kExternalOutputMaxBitrate)});

  handler_manager_ = std::make_shared<HandlerManager>(shared_from_this());
  pipeline_->addService(handler_manager_);
  pipeline_->addService(quality_manager_);
  pipeline_->addService(stats_);

  pipeline_->addFront(std::make_shared<LayerBitrateCalculationHandler>());
  pipeline_->addFront(std::make_shared<QualityFilterHandler>());

  pipeline_->addFront(std::make_shared<ExternalOuputWriter>(shared_from_this()));
  pipeline_->finalize();
  pipeline_initialized_ = true;
}

void ExternalOutput::write(std::shared_ptr<DataPacket> packet) {
  queueData(packet->data, packet->length, packet->type);
}

void ExternalOutput::queueDataAsync(std::shared_ptr<DataPacket> copied_packet) {
  asyncTask([copied_packet] (std::shared_ptr<ExternalOutput> this_ptr) {
    if (!this_ptr->pipeline_initialized_) {
      return;
    }
    this_ptr->pipeline_->write(std::move(copied_packet));
  });
}

int ExternalOutput::deliverAudioData_(std::shared_ptr<DataPacket> audio_packet) {
  std::shared_ptr<DataPacket> copied_packet = std::make_shared<DataPacket>(*audio_packet);
  copied_packet->type = AUDIO_PACKET;
  queueDataAsync(copied_packet);
  return 0;
}

int ExternalOutput::deliverVideoData_(std::shared_ptr<DataPacket> video_packet) {
  if (video_source_ssrc_ == 0) {
    RtpHeader* h = reinterpret_cast<RtpHeader*>(video_packet->data);
    video_source_ssrc_ = h->getSSRC();
  }

  std::shared_ptr<DataPacket> copied_packet = std::make_shared<DataPacket>(*video_packet);
  copied_packet->type = VIDEO_PACKET;
  ext_processor_.processRtpExtensions(copied_packet);
  queueDataAsync(copied_packet);
  return 0;
}

int ExternalOutput::deliverEvent_(MediaEventPtr event) {
  auto output_ptr = shared_from_this();
  worker_->task([output_ptr, event]{
    if (!output_ptr->pipeline_initialized_) {
      return;
    }
    output_ptr->pipeline_->notifyEvent(event);
  });
  return 1;
}

bool ExternalOutput::initContext() {
  if (header_written_) {
    return true;
  }

  if (context_ == nullptr || context_->oformat == nullptr) {
    return false;
  }

  bool init_video = false;
  bool init_audio = false;

  if (hasVideo_ && video_codec_ == AV_CODEC_ID_NONE) {
    return false;
  }

  if (hasAudio_ && audio_codec_ == AV_CODEC_ID_NONE) {
    return false;
  }

  if (hasVideo_ && video_stream_ == nullptr) {
    video_stream_ = avformat_new_stream(context_, nullptr);
    if (video_stream_ == nullptr) {
      ELOG_ERROR("Could not allocate video stream");
      return false;
    }
    init_video = true;
    need_to_send_fir_ = true;
    video_queue_.setTimebase(video_map_.clock_rate);
    video_stream_->id = video_stream_->index;
    video_stream_->codecpar->codec_type = AVMEDIA_TYPE_VIDEO;
    video_stream_->codecpar->codec_id = video_codec_;
    video_stream_->codecpar->width = 640;
    video_stream_->codecpar->height = 480;
    video_stream_->codecpar->format = AV_PIX_FMT_YUV420P;
    video_stream_->time_base = (AVRational) { 1, 30 };
    video_stream_->metadata = genVideoMetadata();
  }

  if (hasAudio_ && audio_stream_ == nullptr) {
    audio_stream_ = avformat_new_stream(context_, nullptr);
    if (audio_stream_ == nullptr) {
      ELOG_ERROR("Could not allocate audio stream");
      return false;
    }
    init_audio = true;
    // Audio-only files do not add a dummy video stream, keeping audio at index 0.
    audio_stream_->id = audio_stream_->index;
    audio_stream_->codecpar->codec_type = AVMEDIA_TYPE_AUDIO;
    audio_stream_->codecpar->codec_id = audio_codec_;
    int sample_rate = audio_map_.clock_rate > 0
        ? static_cast<int>(audio_map_.clock_rate)
        : (audio_codec_ == AV_CODEC_ID_OPUS ? 48000 : 8000);
    int nb_channels = audio_map_.channels > 0
        ? static_cast<int>(audio_map_.channels)
        : (audio_codec_ == AV_CODEC_ID_OPUS ? 2 : 1);
    audio_stream_->codecpar->sample_rate = sample_rate;
    av_channel_layout_default(&audio_stream_->codecpar->ch_layout, nb_channels);
    audio_stream_->time_base = (AVRational) { 1, sample_rate };

    if (audio_codec_ == AV_CODEC_ID_OPUS) {
      // RFC 7845 OpusHead (19 bytes) for compliant Matroska A_OPUS CodecPrivate.
      constexpr int kOpusHeadSize = 19;
      uint8_t* extradata = reinterpret_cast<uint8_t*>(
          av_mallocz(kOpusHeadSize + AV_INPUT_BUFFER_PADDING_SIZE));
      if (extradata != nullptr) {
        memcpy(extradata, "OpusHead", 8);
        extradata[8] = 1;  // version
        extradata[9] = static_cast<uint8_t>(nb_channels);
        AV_WL16(extradata + 10, 0);  // pre-skip
        AV_WL32(extradata + 12, static_cast<uint32_t>(sample_rate));
        AV_WL16(extradata + 16, 0);  // output gain
        extradata[18] = 0;  // channel mapping family
        audio_stream_->codecpar->extradata = extradata;
        audio_stream_->codecpar->extradata_size = kOpusHeadSize;
      }
    }
  }

  if (init_audio || init_video) {
    if (!(context_->oformat->flags & AVFMT_NOFILE)) {
      int open_res = avio_open(&context_->pb, output_url_.c_str(), AVIO_FLAG_WRITE);
      if (open_res < 0) {
        char errbuff[256];
        av_strerror(open_res, errbuff, sizeof(errbuff));
        ELOG_ERROR("Error opening output file %s: %s", output_url_.c_str(), errbuff);
        return false;
      }
    }

    int hdr_res = avformat_write_header(context_, nullptr);
    if (hdr_res < 0) {
      char errbuff[256];
      av_strerror(hdr_res, errbuff, sizeof(errbuff));
      ELOG_ERROR("Error writing header for %s: %s", output_url_.c_str(), errbuff);
      if (!(context_->oformat->flags & AVFMT_NOFILE)) {
        avio_closep(&context_->pb);
      }
      return false;
    }
    header_written_ = true;
  }

  return header_written_;
}

void ExternalOutput::queueData(char* buffer, int length, packetType type) {
  if (!recording_) {
    return;
  }

  RtcpHeader *head = reinterpret_cast<RtcpHeader*>(buffer);
  if (head->isRtcp()) {
    return;
  }

  if (first_data_received_ == time_point()) {
    first_data_received_ = clock::now();
  }
  if (need_to_send_fir_ && video_source_ssrc_) {
    sendFirPacket();
    need_to_send_fir_ = false;
  }

  if (type == VIDEO_PACKET) {
    RtpHeader* h = reinterpret_cast<RtpHeader*>(buffer);
    uint8_t payloadtype = h->getPayloadType();
    if (video_offset_ms_ == -1) {
      video_offset_ms_ = ClockUtils::durationToMs(clock::now() - first_data_received_);
      ELOG_DEBUG("File %s, video offset msec: %llu", output_url_.c_str(), video_offset_ms_);
      video_queue_.setTimebase(video_maps_[payloadtype].clock_rate);
    }

    // If this is a red header, let's push it to our fec_receiver_, which will spit out frames in one
    // of our other callbacks.
    // Otherwise, just stick it straight into the video queue.
    if (payloadtype == RED_90000_PT) {
      // The only things AddReceivedRedPacket uses are headerLength and sequenceNumber.
      // Unfortunately the amount of crap
      // we would have to pull in from the WebRtc project to fully construct
      // a webrtc::RTPHeader object is obscene.  So
      // let's just do this hacky fix.
      if (!fec_receiver_) {
        rtc::ArrayView<const webrtc::RtpExtension> empty_extensions;
        fec_receiver_ = webrtc::UlpfecReceiver::Create(
          h->getSSRC(),
          this,
          empty_extensions);
      }
      webrtc::RTPHeader hacky_header;
      webrtc::RtpPacketReceived hacky_packet;
      hacky_packet.Parse((const uint8_t*)buffer, length);
      // hacky_header.headerLength = h->getHeaderLength();
      // hacky_header.sequenceNumber = h->getSeqNumber();

      // AddReceivedRedPacket returns 0 if there's data to process
      if (0 == fec_receiver_->AddReceivedRedPacket(hacky_packet, ULP_90000_PT)) {
        fec_receiver_->ProcessReceivedFec();
      }
    } else {
      if (discovered_video_pt_.load(std::memory_order_relaxed) == -1 &&
          video_maps_.find(payloadtype) != video_maps_.end()) {
        discovered_video_pt_.store(payloadtype, std::memory_order_release);
      }
      video_queue_.pushPacket(buffer, length);
    }
  } else {
    RtpHeader* h = reinterpret_cast<RtpHeader*>(buffer);
    uint8_t payloadtype = h->getPayloadType();
    if (discovered_audio_pt_.load(std::memory_order_relaxed) == -1 &&
        audio_maps_.find(payloadtype) != audio_maps_.end()) {
      discovered_audio_pt_.store(payloadtype, std::memory_order_release);
    }
    if (audio_offset_ms_ == -1) {
      audio_offset_ms_ = ClockUtils::durationToMs(clock::now() - first_data_received_);
      ELOG_DEBUG("File %s, audio offset msec: %llu", output_url_.c_str(), audio_offset_ms_);

      // Let's also take a moment to set our audio queue timebase.
      if (payloadtype == PCMU_8000_PT) {
        audio_queue_.setTimebase(8000);
      } else if (payloadtype == OPUS_48000_PT) {
        audio_queue_.setTimebase(48000);
      }
    }
    audio_queue_.pushPacket(buffer, length);
  }

  if (audio_queue_.hasData() || video_queue_.hasData()) {
    // One or both of our queues has enough data to write stuff out.  Notify our writer.
    cond_.notify_one();
  }
}

int ExternalOutput::sendFirPacket() {
    if (auto fb_sink = fb_sink_.lock()) {
      RtcpHeader pli_header;
      pli_header.setPacketType(RTCP_PS_Feedback_PT);
      pli_header.setBlockCount(1);
      pli_header.setSSRC(55543);
      pli_header.setSourceSSRC(video_source_ssrc_);
      pli_header.setLength(2);
      char *buf = reinterpret_cast<char*>(&pli_header);
      int len = (pli_header.getLength() + 1) * 4;
      std::shared_ptr<DataPacket> pli_packet = std::make_shared<DataPacket>(0, buf, len, VIDEO_PACKET);
      fb_sink->deliverFeedback(pli_packet);
      return len;
    }
    return -1;
}

void ExternalOutput::sendLoop() {
  while (recording_) {
    boost::unique_lock<boost::mutex> lock(mtx_);
    cond_.wait(lock);
    while (audio_queue_.hasData()) {
      boost::shared_ptr<DataPacket> audio_packet = audio_queue_.popPacket();
      writeAudioData(audio_packet->data, audio_packet->length);
    }
    while (video_queue_.hasData()) {
      boost::shared_ptr<DataPacket> video_packet = video_queue_.popPacket();
      writeVideoData(video_packet->data, video_packet->length);
    }
    if (!inited_ && first_data_received_ != time_point()) {
      inited_ = true;
    }
  }

  // Since we're bailing, let's completely drain our queues of all data.
  while (audio_queue_.getSize() > 0) {
    boost::shared_ptr<DataPacket> audio_packet = audio_queue_.popPacket(true);  // ignore our minimum depth check
    writeAudioData(audio_packet->data, audio_packet->length);
  }
  while (video_queue_.getSize() > 0) {
    boost::shared_ptr<DataPacket> video_packet = video_queue_.popPacket(true);  // ignore our minimum depth check
    writeVideoData(video_packet->data, video_packet->length);
  }
}

AVDictionary* ExternalOutput::genVideoMetadata() {
    AVDictionary* dict = NULL;
    switch (ext_processor_.getVideoRotation()) {
      case kVideoRotation_0:
        av_dict_set(&dict, "rotate", "0", 0);
        break;
      case kVideoRotation_90:
        av_dict_set(&dict, "rotate", "90", 0);
        break;
      case kVideoRotation_180:
        av_dict_set(&dict, "rotate", "180", 0);
        break;
      case kVideoRotation_270:
        av_dict_set(&dict, "rotate", "270", 0);
        break;
      default:
        av_dict_set(&dict, "rotate", "0", 0);
        break;
    }
    return dict;
}
}  // namespace erizo

