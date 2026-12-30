// Copyright (c) 2026 Laith Shehab. SPDX-License-Identifier: GPL-2.0-or-later
#include "h264_decoder.hpp"

#include <cstring>

extern "C" {
#include <libavcodec/avcodec.h>
}

namespace muc {

NalSummary scan_annexb(const std::uint8_t* data, std::size_t size)
{
    NalSummary summary;
    for (std::size_t i = 0; i + 3 < size; ++i) {
        if (data[i] != 0 || data[i + 1] != 0 || data[i + 2] != 1) continue;
        const int type = data[i + 3] & 0x1F;
        if (type == 7) summary.sps = true;
        if (type == 8) summary.pps = true;
        if (type == 5) summary.idr = true;
        if (type >= 1 && type <= 5) summary.slice = true;
        i += 3;
    }
    return summary;
}

H264Decoder::H264Decoder()
{
    frame_ = av_frame_alloc();
    packet_ = av_packet_alloc();
    open();
}

H264Decoder::~H264Decoder()
{
    close();
    av_frame_free(&frame_);
    av_packet_free(&packet_);
}

bool H264Decoder::open()
{
    const AVCodec* codec = avcodec_find_decoder(AV_CODEC_ID_H264);
    if (!codec) return false;
    context_ = avcodec_alloc_context3(codec);
    if (!context_) return false;
    context_->flags |= AV_CODEC_FLAG_LOW_DELAY;
    // Frame threading would add one frame of latency per thread.
    context_->thread_type = FF_THREAD_SLICE;
    context_->thread_count = 0;
    if (avcodec_open2(context_, codec, nullptr) < 0) {
        close();
        return false;
    }
    return true;
}

void H264Decoder::close() { avcodec_free_context(&context_); }

void H264Decoder::reset()
{
    close();
    open();
    parameter_sets_.clear();
    waiting_for_keyframe_ = true;
}

void H264Decoder::skip_to_keyframe()
{
    if (context_) avcodec_flush_buffers(context_);
    waiting_for_keyframe_ = true;
}

H264Decoder::Result H264Decoder::decode(const std::uint8_t* data, std::size_t size,
                                        std::int64_t timestamp, const FrameHandler& on_frame)
{
    if (!context_ || !frame_ || !packet_ || size == 0) return Result::Error;
    const NalSummary nal = scan_annexb(data, size);

    // MediaCodec emits SPS/PPS as a packet of their own; keep them for later.
    if (nal.sps && !nal.slice) {
        parameter_sets_.assign(data, data + size);
        return Result::NeedKeyframe;
    }

    std::size_t prefix = 0;
    if (waiting_for_keyframe_) {
        if (!nal.idr) return Result::NeedKeyframe;
        if (!(nal.sps && nal.pps)) {
            if (parameter_sets_.empty()) return Result::MissingParameterSets;
            prefix = parameter_sets_.size();
        }
    }

    if (av_new_packet(packet_, static_cast<int>(prefix + size)) < 0) return Result::Error;
    if (prefix) std::memcpy(packet_->data, parameter_sets_.data(), prefix);
    std::memcpy(packet_->data + prefix, data, size);
    packet_->pts = timestamp;

    const int sent = avcodec_send_packet(context_, packet_);
    av_packet_unref(packet_);
    if (sent < 0) {
        skip_to_keyframe();
        return Result::Error;
    }
    waiting_for_keyframe_ = false;

    while (avcodec_receive_frame(context_, frame_) == 0) {
        on_frame(*frame_, frame_->pts);
        av_frame_unref(frame_);
    }
    return Result::Decoded;
}

} // namespace muc
