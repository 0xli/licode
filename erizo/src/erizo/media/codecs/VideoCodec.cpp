/**
 * VideoCodec.cpp
 */
#include "media/codecs/VideoCodec.h"

#include <cstdio>
#include <cstring>
#include <string>

using std::memcpy;

namespace erizo {

DEFINE_LOGGER(VideoEncoder, "media.codecs.VideoEncoder");
DEFINE_LOGGER(VideoDecoder, "media.codecs.VideoDecoder");

inline AVCodecID VideoCodecID2ffmpegDecoderID(VideoCodecID codec) {
  switch (codec) {
    case VIDEO_CODEC_H264: return AV_CODEC_ID_H264;
    case VIDEO_CODEC_VP8: return AV_CODEC_ID_VP8;
    case VIDEO_CODEC_MPEG4: return AV_CODEC_ID_MPEG4;
    default: return AV_CODEC_ID_VP8;
  }
}

VideoEncoder::VideoEncoder() {
  vCoder = nullptr;
  coder_context_ = nullptr;
  next_coder_context_ = nullptr;
  cPicture = nullptr;
  keyframe_requested_ = false;
  target_bitrate_ = 0;
  target_width_ = 0;
  target_height_ = 0;
}

VideoEncoder::~VideoEncoder() {
  this->closeEncoder();
}

int VideoEncoder::initEncoder(const VideoCodecInfo& info) {
  vCoder = avcodec_find_encoder(VideoCodecID2ffmpegDecoderID(info.codec));
  if (!vCoder) {
    ELOG_DEBUG("Video codec not found for encoder");
    return -1;
  }

  coder_context_ = avcodec_alloc_context3(vCoder);
  if (!coder_context_) {
    ELOG_DEBUG("Error allocating coder_context_");
    return -2;
  }

  coder_context_->bit_rate = info.bitRate;
  coder_context_->rc_min_rate = info.bitRate;
  coder_context_->rc_max_rate = info.bitRate;  // VPX_CBR
  target_bitrate_ = info.bitRate;
  coder_context_->qmin = 0;
  coder_context_->qmax = 40;  // rc_quantifiers
  coder_context_->profile = 3;
  coder_context_->rc_initial_buffer_occupancy = 500;
  coder_context_->rc_buffer_size = 1000;

  coder_context_->width = info.width;
  coder_context_->height = info.height;
  target_width_ = info.width;
  target_height_ = info.height;
  coder_context_->pix_fmt = AV_PIX_FMT_YUV420P;
  coder_context_->time_base = (AVRational) {1, 90000};

  coder_context_->sample_aspect_ratio = (AVRational) { info.width, info.height };
  coder_context_->thread_count = 4;

  if (avcodec_open2(coder_context_, vCoder, nullptr) < 0) {
    ELOG_DEBUG("Error opening video encoder");
    avcodec_free_context(&coder_context_);
    return -3;
  }

  cPicture = av_frame_alloc();
  if (!cPicture) {
    ELOG_DEBUG("Error allocating video frame");
    avcodec_free_context(&coder_context_);
    return -4;
  }

  ELOG_DEBUG("videoCoder configured successfully %d x %d", coder_context_->width,
      coder_context_->height);
  return 0;
}

void VideoEncoder::requestKeyframe() {
  keyframe_requested_ = true;
}

void VideoEncoder::setTargetBitrate(uint64_t bitrate) {
  target_bitrate_ = bitrate;
  restartContext();
}

void VideoEncoder::setResolution(int width, int height) {
  target_width_ = width;
  target_height_ = height;
  restartContext();
}

void VideoEncoder::maybeSwapContext() {
  if (next_coder_context_) {
    avcodec_free_context(&coder_context_);
    coder_context_ = next_coder_context_;
    next_coder_context_ = nullptr;
    if (avcodec_open2(coder_context_, vCoder, nullptr) < 0) {
      ELOG_DEBUG("Error opening video encoder");
    }
  }
}

void VideoEncoder::restartContext() {
  avcodec_free_context(&next_coder_context_);
  next_coder_context_ = avcodec_alloc_context3(vCoder);
  if (!next_coder_context_) {
    ELOG_DEBUG("Error allocating next_coder_context_");
    return;
  }

  next_coder_context_->bit_rate = target_bitrate_;
  next_coder_context_->rc_min_rate = target_bitrate_;
  next_coder_context_->rc_max_rate = target_bitrate_;  // VPX_CBR
  next_coder_context_->qmin = 0;
  next_coder_context_->qmax = 40;  // rc_quantifiers
  next_coder_context_->profile = 3;
  next_coder_context_->rc_initial_buffer_occupancy = 500;
  next_coder_context_->rc_buffer_size = 1000;

  next_coder_context_->width = target_width_;
  next_coder_context_->height = target_height_;
  next_coder_context_->pix_fmt = AV_PIX_FMT_YUV420P;
  next_coder_context_->time_base = (AVRational) {1, 90000};

  next_coder_context_->sample_aspect_ratio = (AVRational) { target_width_, target_height_ };
  next_coder_context_->thread_count = 4;
}

int VideoEncoder::encodeVideo(unsigned char* inBuffer, int /*inLength*/, unsigned char* outBuffer, int outLength) {
  if (!coder_context_ || !cPicture || !inBuffer || !outBuffer || outLength <= 0) {
    return -1;
  }

  int size = coder_context_->width * coder_context_->height;

  cPicture->width = coder_context_->width;
  cPicture->height = coder_context_->height;
  cPicture->format = coder_context_->pix_fmt;
  cPicture->pts = AV_NOPTS_VALUE;
  cPicture->data[0] = inBuffer;
  cPicture->data[1] = inBuffer + size;
  cPicture->data[2] = inBuffer + size + size / 4;
  cPicture->linesize[0] = coder_context_->width;
  cPicture->linesize[1] = coder_context_->width / 2;
  cPicture->linesize[2] = coder_context_->width / 2;

  if (keyframe_requested_) {
    cPicture->pict_type = AV_PICTURE_TYPE_I;
    cPicture->flags |= AV_FRAME_FLAG_KEY;
    keyframe_requested_ = false;
  } else {
    cPicture->flags &= ~AV_FRAME_FLAG_KEY;
    cPicture->pict_type = AV_PICTURE_TYPE_P;
  }

  AVPacket* pkt = av_packet_alloc();
  if (!pkt) {
    return AVERROR(ENOMEM);
  }

  int ret = avcodec_send_frame(coder_context_, cPicture);
  if (ret < 0) {
    ELOG_DEBUG("Error sending video frame to encoder %d", ret);
    av_packet_free(&pkt);
    return ret;
  }

  ret = avcodec_receive_packet(coder_context_, pkt);
  if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) {
    av_packet_free(&pkt);
    return 0;
  }
  if (ret < 0) {
    ELOG_DEBUG("Error receiving encoded video packet %d", ret);
    av_packet_free(&pkt);
    return ret;
  }

  if (pkt->size > outLength) {
    ELOG_ERROR("Encoded video packet size %d exceeds output buffer length %d", pkt->size, outLength);
    av_packet_free(&pkt);
    return AVERROR(ENOMEM);
  }

  int encoded_size = pkt->size;
  memcpy(outBuffer, pkt->data, encoded_size);
  av_packet_free(&pkt);
  return encoded_size;
}

int VideoEncoder::closeEncoder() {
  if (coder_context_ != nullptr) {
    if (avcodec_is_open(coder_context_)) {
      avcodec_send_frame(coder_context_, nullptr);
    }
    avcodec_free_context(&coder_context_);
  }
  if (next_coder_context_ != nullptr) {
    avcodec_free_context(&next_coder_context_);
  }
  if (cPicture != nullptr) {
    av_frame_free(&cPicture);
  }
  vCoder = nullptr;
  return 0;
}

VideoDecoder::VideoDecoder() {
  vDecoder = nullptr;
  vDecoderContext = nullptr;
  dPicture = nullptr;
  initWithContext_ = false;
}

VideoDecoder::~VideoDecoder() {
  this->closeDecoder();
}

int VideoDecoder::initDecoder(const VideoCodecInfo& info) {
  ELOG_DEBUG("Init Decoder");
  closeDecoder();
  initWithContext_ = false;

  vDecoder = avcodec_find_decoder(VideoCodecID2ffmpegDecoderID(info.codec));
  if (!vDecoder) {
    ELOG_DEBUG("Error getting video decoder");
    return -1;
  }

  vDecoderContext = avcodec_alloc_context3(vDecoder);
  if (!vDecoderContext) {
    ELOG_DEBUG("Error allocating decoder context");
    return -1;
  }

  ELOG_DEBUG("Decoder width %d height %d", info.width, info.height);
  vDecoderContext->width = info.width;
  vDecoderContext->height = info.height;

  if (avcodec_open2(vDecoderContext, vDecoder, nullptr) < 0) {
    ELOG_DEBUG("Error opening video decoder");
    avcodec_free_context(&vDecoderContext);
    return -1;
  }

  dPicture = av_frame_alloc();
  if (!dPicture) {
    ELOG_DEBUG("Error allocating video frame");
    avcodec_free_context(&vDecoderContext);
    return -1;
  }

  return 0;
}

int VideoDecoder::initDecoder(const AVCodecParameters* codecpar) {
  ELOG_DEBUG("Init Decoder with codec parameters");
  if (!codecpar) {
    return -1;
  }
  closeDecoder();
  initWithContext_ = false;

  ELOG_DEBUG("Decoder width %d height %d", codecpar->width, codecpar->height);
  vDecoder = avcodec_find_decoder(codecpar->codec_id);
  if (!vDecoder) {
    ELOG_DEBUG("Error getting video decoder");
    return -1;
  }

  vDecoderContext = avcodec_alloc_context3(vDecoder);
  if (!vDecoderContext) {
    ELOG_DEBUG("Error allocating decoder context");
    return -1;
  }

  if (avcodec_parameters_to_context(vDecoderContext, codecpar) < 0) {
    ELOG_DEBUG("Error copying codec parameters to decoder context");
    avcodec_free_context(&vDecoderContext);
    return -1;
  }

  if (avcodec_open2(vDecoderContext, vDecoder, nullptr) < 0) {
    ELOG_DEBUG("Error opening video decoder");
    avcodec_free_context(&vDecoderContext);
    return -1;
  }

  dPicture = av_frame_alloc();
  if (!dPicture) {
    ELOG_DEBUG("Error allocating video frame");
    avcodec_free_context(&vDecoderContext);
    return -1;
  }

  return 0;
}

int VideoDecoder::initDecoder(AVCodecContext* context) {
  ELOG_DEBUG("Init Decoder with context");
  if (!context) {
    return -1;
  }
  closeDecoder();
  initWithContext_ = true;

  ELOG_DEBUG("Decoder width %d height %d", context->width, context->height);
  vDecoder = avcodec_find_decoder(context->codec_id);
  if (!vDecoder) {
    ELOG_DEBUG("Error getting video decoder");
    return -1;
  }
  vDecoderContext = context;

  if (!avcodec_is_open(vDecoderContext)) {
    if (avcodec_open2(vDecoderContext, vDecoder, nullptr) < 0) {
      ELOG_DEBUG("Error opening video decoder");
      vDecoderContext = nullptr;
      return -1;
    }
  }

  dPicture = av_frame_alloc();
  if (!dPicture) {
    ELOG_DEBUG("Error allocating video frame");
    vDecoderContext = nullptr;
    return -1;
  }

  return 0;
}

int VideoDecoder::decodeVideo(unsigned char* inBuff, int inBuffLen,
    unsigned char* outBuff, int outBuffLen, int* gotFrame) {
  if (gotFrame != nullptr) {
    *gotFrame = 0;
  }
  if (vDecoder == nullptr || vDecoderContext == nullptr || dPicture == nullptr) {
    ELOG_DEBUG("Init Codec First");
    return -1;
  }
  if (!inBuff || inBuffLen <= 0 || !outBuff) {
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

  int ret = avcodec_send_packet(vDecoderContext, avpkt);
  av_packet_free(&avpkt);
  if (ret < 0) {
    ELOG_DEBUG("Error sending video packet to decoder");
    return -1;
  }

  ret = avcodec_receive_frame(vDecoderContext, dPicture);
  if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) {
    return -1;
  }
  if (ret < 0) {
    ELOG_DEBUG("Error receiving decoded video frame");
    return -1;
  }

  if (gotFrame != nullptr) {
    *gotFrame = 1;
  }

  int width = dPicture->width > 0 ? dPicture->width : vDecoderContext->width;
  int height = dPicture->height > 0 ? dPicture->height : vDecoderContext->height;
  int outSize = height * width;

  if (outBuffLen < (outSize * 3 / 2)) {
    av_frame_unref(dPicture);
    return outSize * 3 / 2;
  }

  unsigned char* lum = outBuff;
  unsigned char* cromU = outBuff + outSize;
  unsigned char* cromV = outBuff + outSize + outSize / 4;

  unsigned char* src = dPicture->data[0];
  int src_linesize = dPicture->linesize[0];
  int dst_linesize = width;
  for (int i = height; i > 0; i--) {
    memcpy(lum, src, dst_linesize);
    lum += dst_linesize;
    src += src_linesize;
  }

  src = dPicture->data[1];
  src_linesize = dPicture->linesize[1];
  dst_linesize = width / 2;
  for (int i = height / 2; i > 0; i--) {
    memcpy(cromU, src, dst_linesize);
    cromU += dst_linesize;
    src += src_linesize;
  }

  src = dPicture->data[2];
  src_linesize = dPicture->linesize[2];
  dst_linesize = width / 2;
  for (int i = height / 2; i > 0; i--) {
    memcpy(cromV, src, dst_linesize);
    cromV += dst_linesize;
    src += src_linesize;
  }

  av_frame_unref(dPicture);
  return outSize * 3 / 2;
}

int VideoDecoder::closeDecoder() {
  if (vDecoderContext != nullptr) {
    if (!initWithContext_) {
      if (avcodec_is_open(vDecoderContext)) {
        avcodec_send_packet(vDecoderContext, nullptr);
      }
      avcodec_free_context(&vDecoderContext);
    } else {
      vDecoderContext = nullptr;
    }
  }
  if (dPicture != nullptr) {
    av_frame_free(&dPicture);
  }
  vDecoder = nullptr;
  initWithContext_ = false;
  return 0;
}

}  // namespace erizo
