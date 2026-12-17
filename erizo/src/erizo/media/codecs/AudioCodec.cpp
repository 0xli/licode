/**
 * AudioCodec.cpp
 */
#include "media/codecs/AudioCodec.h"

extern "C" {
#include <libavutil/channel_layout.h>
#include <libavutil/samplefmt.h>
}

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

using std::memcpy;

namespace erizo {

DEFINE_LOGGER(AudioEncoder, "media.codecs.AudioEncoder");
DEFINE_LOGGER(AudioDecoder, "media.codecs.AudioDecoder");

inline AVCodecID AudioCodecID2ffmpegDecoderID(AudioCodecID codec) {
  switch (codec) {
    case AUDIO_CODEC_PCM_U8: return AV_CODEC_ID_PCM_U8;
    case AUDIO_CODEC_OPUS: return AV_CODEC_ID_OPUS;
    case AUDIO_CODEC_VORBIS: return AV_CODEC_ID_VORBIS;
    default: return AV_CODEC_ID_PCM_U8;
  }
}

inline AVSampleFormat AudioCodecID2SampleFmt(AudioCodecID codec) {
  switch (codec) {
    case AUDIO_CODEC_PCM_U8: return AV_SAMPLE_FMT_U8;
    case AUDIO_CODEC_VORBIS: return AV_SAMPLE_FMT_FLTP;
    case AUDIO_CODEC_OPUS: return AV_SAMPLE_FMT_FLT;
    default: return AV_SAMPLE_FMT_U8;
  }
}

AudioEncoder::AudioEncoder() {
  aCoder_ = nullptr;
  aCoderContext_ = nullptr;
  aFrame_ = nullptr;
}

AudioEncoder::~AudioEncoder() {
  ELOG_DEBUG("AudioEncoder Destructor");
  this->closeEncoder();
}

int AudioEncoder::initEncoder(const AudioCodecInfo& mediaInfo) {
  ELOG_DEBUG("Init audioEncoder begin");
  aCoder_ = avcodec_find_encoder(AudioCodecID2ffmpegDecoderID(mediaInfo.codec));
  if (!aCoder_) {
    ELOG_DEBUG("Audio Codec not found");
    return false;
  }

  aCoderContext_ = avcodec_alloc_context3(aCoder_);
  if (!aCoderContext_) {
    ELOG_DEBUG("Memory error allocating audio coder context");
    return false;
  }

  aCoderContext_->sample_fmt = AudioCodecID2SampleFmt(mediaInfo.codec);
  if (mediaInfo.bitRate > 0) {
    aCoderContext_->bit_rate = mediaInfo.bitRate;
  }
  aCoderContext_->sample_rate = mediaInfo.sampleRate > 0 ? mediaInfo.sampleRate : 8000;
  av_channel_layout_default(&aCoderContext_->ch_layout, 1);

  char errbuff[500];
  int res = avcodec_open2(aCoderContext_, aCoder_, nullptr);
  if (res != 0) {
    av_strerror(res, errbuff, sizeof(errbuff));
    ELOG_DEBUG("fail when opening audio encoder %s", errbuff);
    avcodec_free_context(&aCoderContext_);
    return -1;
  }
  ELOG_DEBUG("Init audioEncoder end");
  return true;
}

int AudioEncoder::encodeAudio(unsigned char* inBuffer, int nSamples, AVPacket* pkt) {
  if (!aCoderContext_ || !pkt) {
    ELOG_ERROR("audio encoder not initialized or null packet");
    return -1;
  }

  AVFrame* frame = av_frame_alloc();
  if (!frame) {
    ELOG_ERROR("could not allocate audio frame");
    return 0;
  }

  int frame_samples = aCoderContext_->frame_size > 0 ? aCoderContext_->frame_size : nSamples;
  if (frame_samples <= 0) {
    av_frame_free(&frame);
    return 0;
  }

  frame->nb_samples = frame_samples;
  frame->format = aCoderContext_->sample_fmt;
  int ret = av_channel_layout_copy(&frame->ch_layout, &aCoderContext_->ch_layout);
  if (ret < 0) {
    ELOG_ERROR("could not copy audio channel layout");
    av_frame_free(&frame);
    return 0;
  }

  ELOG_DEBUG("channels %d, frame_size %d, sample_fmt %d",
      aCoderContext_->ch_layout.nb_channels, frame_samples,
      aCoderContext_->sample_fmt);

  ret = av_frame_get_buffer(frame, 0);
  if (ret < 0) {
    ELOG_ERROR("could not allocate audio frame buffers");
    av_frame_free(&frame);
    return 0;
  }

  ret = av_frame_make_writable(frame);
  if (ret < 0) {
    ELOG_ERROR("could not make audio frame writable");
    av_frame_free(&frame);
    return 0;
  }

  if (inBuffer != nullptr) {
    int nb_channels = aCoderContext_->ch_layout.nb_channels;
    int plane_size = 0;
    int buffer_size = av_samples_get_buffer_size(&plane_size, nb_channels,
        frame_samples, aCoderContext_->sample_fmt, 1);
    if (buffer_size < 0) {
      ELOG_ERROR("could not compute audio sample buffer size");
      av_frame_free(&frame);
      return 0;
    }
    if (av_sample_fmt_is_planar(aCoderContext_->sample_fmt)) {
      for (int ch = 0; ch < nb_channels; ++ch) {
        memcpy(frame->extended_data[ch], inBuffer + ch * plane_size, plane_size);
      }
    } else {
      memcpy(frame->extended_data[0], inBuffer, buffer_size);
    }
  }

  ret = avcodec_send_frame(aCoderContext_, frame);
  av_frame_free(&frame);
  if (ret < 0) {
    ELOG_ERROR("error sending audio frame to encoder");
    return 0;
  }

  ret = avcodec_receive_packet(aCoderContext_, pkt);
  if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) {
    return 0;
  }
  if (ret < 0) {
    ELOG_ERROR("error receiving encoded audio packet");
    return 0;
  }

  ELOG_DEBUG("Got OUTPUT size %d", pkt->size);
  return pkt->size;
}

int AudioEncoder::closeEncoder() {
  if (aCoderContext_ != nullptr) {
    if (avcodec_is_open(aCoderContext_)) {
      avcodec_send_frame(aCoderContext_, nullptr);
    }
    avcodec_free_context(&aCoderContext_);
  }
  if (aFrame_ != nullptr) {
    av_frame_free(&aFrame_);
  }
  aCoder_ = nullptr;
  return 0;
}

AudioDecoder::AudioDecoder() {
  aDecoder_ = nullptr;
  aDecoderContext_ = nullptr;
  dFrame_ = nullptr;
}

AudioDecoder::~AudioDecoder() {
  ELOG_DEBUG("AudioDecoder Destructor");
  this->closeDecoder();
}

int AudioDecoder::initDecoder(const AudioCodecInfo& info) {
  aDecoder_ = avcodec_find_decoder(AudioCodecID2ffmpegDecoderID(info.codec));
  if (!aDecoder_) {
    ELOG_DEBUG("Audio decoder not found");
    return false;
  }

  aDecoderContext_ = avcodec_alloc_context3(aDecoder_);
  if (!aDecoderContext_) {
    ELOG_DEBUG("Error allocating audio decoder context");
    return false;
  }

  if (info.bitRate > 0) {
    aDecoderContext_->bit_rate = info.bitRate;
  }
  aDecoderContext_->sample_rate = info.sampleRate > 0 ? info.sampleRate : 8000;
  av_channel_layout_default(&aDecoderContext_->ch_layout, 1);

  if (avcodec_open2(aDecoderContext_, aDecoder_, nullptr) < 0) {
    ELOG_DEBUG("Error opening audio decoder");
    avcodec_free_context(&aDecoderContext_);
    return false;
  }

  dFrame_ = av_frame_alloc();
  if (!dFrame_) {
    ELOG_DEBUG("Error allocating audio decoder frame");
    avcodec_free_context(&aDecoderContext_);
    return false;
  }
  return true;
}

int AudioDecoder::initDecoder(AVCodecContext* /*context*/) {
  return 0;
}

int AudioDecoder::decodeAudio(unsigned char* inBuff, int inBuffLen,
    unsigned char* outBuff, int outBuffLen, int* gotFrame) {
  if (gotFrame != nullptr) {
    *gotFrame = 0;
  }
  if (!aDecoderContext_ || !inBuff || inBuffLen <= 0 || !outBuff || outBuffLen <= 0) {
    return -1;
  }

  AVPacket* avpkt = av_packet_alloc();
  if (!avpkt) {
    return -1;
  }
  if (av_new_packet(avpkt, inBuffLen) < 0) {
    av_packet_free(&avpkt);
    return -1;
  }
  memcpy(avpkt->data, inBuff, inBuffLen);

  int ret = avcodec_send_packet(aDecoderContext_, avpkt);
  av_packet_free(&avpkt);
  if (ret < 0) {
    ELOG_DEBUG("Error sending audio packet to decoder");
    return -1;
  }

  AVFrame* frame = dFrame_ ? dFrame_ : av_frame_alloc();
  bool owns_local_frame = (frame != dFrame_);
  if (!frame) {
    return -1;
  }

  int decSize = 0;
  while (true) {
    ret = avcodec_receive_frame(aDecoderContext_, frame);
    if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) {
      break;
    }
    if (ret < 0) {
      ELOG_DEBUG("Error receiving decoded audio frame");
      if (owns_local_frame) {
        av_frame_free(&frame);
      } else {
        av_frame_unref(frame);
      }
      return -1;
    }

    int nb_channels = frame->ch_layout.nb_channels > 0
        ? frame->ch_layout.nb_channels
        : aDecoderContext_->ch_layout.nb_channels;
    AVSampleFormat sample_fmt = static_cast<AVSampleFormat>(frame->format);
    int plane_size = 0;
    int data_size = av_samples_get_buffer_size(&plane_size,
        nb_channels, frame->nb_samples, sample_fmt, 1);
    if (data_size < 0 || decSize + data_size > outBuffLen) {
      ELOG_DEBUG("output buffer size is too small for the current frame");
      av_frame_unref(frame);
      if (owns_local_frame) {
        av_frame_free(&frame);
      }
      return AVERROR(EINVAL);
    }

    if (av_sample_fmt_is_planar(sample_fmt)) {
      for (int ch = 0; ch < nb_channels; ++ch) {
        memcpy(outBuff + decSize, frame->extended_data[ch], plane_size);
        decSize += plane_size;
      }
    } else {
      memcpy(outBuff + decSize, frame->extended_data[0], data_size);
      decSize += data_size;
    }

    if (gotFrame != nullptr) {
      *gotFrame = 1;
    }
    av_frame_unref(frame);
  }

  if (owns_local_frame) {
    av_frame_free(&frame);
  }

  if (decSize <= 0) {
    ELOG_DEBUG("Audio decoding produced no samples");
    return -1;
  }

  return decSize;
}

int AudioDecoder::closeDecoder() {
  if (aDecoderContext_ != nullptr) {
    if (avcodec_is_open(aDecoderContext_)) {
      avcodec_send_packet(aDecoderContext_, nullptr);
    }
    avcodec_free_context(&aDecoderContext_);
  }
  if (dFrame_ != nullptr) {
    av_frame_free(&dFrame_);
  }
  aDecoder_ = nullptr;
  return 0;
}
}  // namespace erizo
